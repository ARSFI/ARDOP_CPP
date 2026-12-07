' trace: ARDOP_Win's receive path stage by stage, so a port can be checked
' one stage at a time.
'
' Replays the receive half of ARDOPprotocol.ProcessNewSamples (FEC mode,
' unconnected, so none of the IRS/BREAK branches) on a fresh TNC, calling
' upstream's own DemodulateDecode12K routines in the same order on the same
' 1024-sample capture blocks as DecodeSamples, and records an event at each
' state change: leader found (read pointer, offset, S:N), symbol framing,
' frame sync, frame type, frame decode.  Doubles are recorded as their IEEE
' bit patterns; the mixed and filtered sample buffer as a SHA-256.
'
' The replay must reach the same result as ProcessNewSamples itself;
' Trace checks that and fails otherwise.

Imports System.IO
Imports System.Security.Cryptography
Imports System.Text

Module Trace
    Private Function Bits(d As Double) As String
        Return BitConverter.DoubleToInt64Bits(d).ToString("X16")
    End Function

    Private Function Sha(samples As Int32(), count As Integer) As String
        Dim bytes(count * 4 - 1) As Byte
        For i As Integer = 0 To count - 1
            Dim v = samples(i)
            bytes(4 * i) = CByte(v And &HFF)
            bytes(4 * i + 1) = CByte((v >> 8) And &HFF)
            bytes(4 * i + 2) = CByte((v >> 16) And &HFF)
            bytes(4 * i + 3) = CByte((v >> 24) And &HFF)
        Next
        Using h = SHA256.Create()
            Return BitConverter.ToString(h.ComputeHash(bytes)).Replace("-", "").ToLowerInvariant()
        End Using
    End Function

    Private Function Hex(bytes As Byte()) As String
        If bytes Is Nothing Then Return Nothing
        Dim sb As New StringBuilder(bytes.Length * 2)
        For Each b In bytes
            sb.Append(b.ToString("X2"))
        Next
        Return sb.ToString()
    End Function

    ' Events for one WAV.  `samples` are the frame samples; the same silence
    ' as DecodeSamples is added before and after.
    Friend Function TraceSamples(samples As Int32(), leaderMs As Integer) As List(Of Object)
        Dim tnc = Program.NewTnc(leaderMs)
        Dim demod = tnc.objDemod
        Dim events As New List(Of Object)
        Dim padded As New List(Of Int32)
        padded.AddRange(New Int32(Program.SampleRate \ 2 - 1) {})
        padded.AddRange(samples)
        padded.AddRange(New Int32(Program.SampleRate - 1) {})

        Dim rcvd(-1) As Int32
        Dim rptr As Integer = 0
        Dim offsetHz As Double = 0
        Dim sn As Int32
        Dim frameType As Integer = -1
        Dim samplesToComplete As Integer = 0
        State = ReceiveState.SearchingForLeader
        Dim info As New FrameInfo()

        Dim discard = Sub()
                          If rcvd.Length - rptr <= 0 Then
                              rcvd = New Int32(-1) {}
                          Else
                              Dim t(rcvd.Length - rptr - 1) As Int32
                              Array.Copy(rcvd, rptr, t, 0, t.Length)
                              rcvd = t
                          End If
                          rptr = 0
                      End Sub
        Dim ev = Function(blk As Integer, name As String) As Dictionary(Of String, Object)
                     Dim d As New Dictionary(Of String, Object) From {{"block", blk}, {"event", name}}
                     events.Add(d)
                     Return d
                 End Function
        Dim filtered = Function() As String
                           Return Sha(demod.intFilteredMixedSamples, demod.intFilteredMixedSamples.Length)
                       End Function

        Const BlockLen As Integer = 1024
        Dim block As Integer = 0
        For start As Integer = 0 To padded.Count - 1 Step BlockLen
            Dim n = Math.Min(BlockLen, padded.Count - start)
            ' Int16 round trip, as the capture bytes are.
            Dim w = rcvd.Length
            ReDim Preserve rcvd(rcvd.Length + n - 1)
            For i As Integer = 0 To n - 1
                rcvd(w + i) = CShort(Math.Max(-32768, Math.Min(32767, padded(start + i))))
            Next
            Do ' one pass of ProcessNewSamples; Exit Do = Exit Sub
                If State = ReceiveState.SearchingForLeader Then
                    While State = ReceiveState.SearchingForLeader And (rptr + 1200 <= rcvd.Length)
                        If demod.SearchFor2ToneLeader3(rcvd, rptr, offsetHz, sn) Then
                            Dim e = ev(block, "leader")
                            e("rptr") = rptr : e("offsetBits") = Bits(offsetHz) : e("snDb") = sn
                            demod.InitializeMixedSamples()
                            State = ReceiveState.AcquireSymbolSync
                        End If
                    End While
                    If State = ReceiveState.SearchingForLeader Then discard() : Exit Do
                End If
                If State = ReceiveState.AcquireSymbolSync Then
                    demod.MixNCOFilter(rcvd, rptr, offsetHz)
                    If (demod.intFilteredMixedSamples.Length - demod.intMFSReadPtr) > 720 Then
                        Dim before = demod.intMFSReadPtr
                        Dim ok = demod.Acquire2ToneLeaderSymbolFraming()
                        Dim e = ev(block, "symbolSync")
                        e("ok") = ok : e("mfsReadPtr") = demod.intMFSReadPtr : e("filteredLength") = demod.intFilteredMixedSamples.Length
                        e("filteredSha") = filtered()
                        If ok Then
                            State = ReceiveState.AcquireFrameSync
                        Else
                            discard() : demod.ClearAllMixedSamples() : State = ReceiveState.SearchingForLeader : Exit Do
                        End If
                    End If
                End If
                If State = ReceiveState.AcquireFrameSync Then
                    demod.MixNCOFilter(rcvd, rptr, offsetHz)
                    If demod.AcquireFrameSyncRSB() Then
                        Dim e = ev(block, "frameSync")
                        e("mfsReadPtr") = demod.intMFSReadPtr : e("leaderRcvdMs") = demod.intLeaderRcvdMs
                        e("filteredLength") = demod.intFilteredMixedSamples.Length : e("filteredSha") = filtered()
                        State = ReceiveState.AcquireFrameType
                    ElseIf demod.intMFSReadPtr > 24 * MCB.LeaderLength Then
                        Dim e = ev(block, "frameSyncTimeout")
                        e("mfsReadPtr") = demod.intMFSReadPtr
                        discard() : demod.ClearAllMixedSamples() : State = ReceiveState.SearchingForLeader
                    End If
                End If
                If State = ReceiveState.AcquireFrameType Then
                    demod.MixNCOFilter(rcvd, rptr, offsetHz)
                    frameType = demod.Acquire4FSKFrameType()
                    If frameType = -2 Then Exit Do
                    Dim e = ev(block, "frameType")
                    e("frameType") = frameType : e("mfsReadPtr") = demod.intMFSReadPtr
                    e("filteredLength") = demod.intFilteredMixedSamples.Length : e("filteredSha") = filtered()
                    e("lastRcvdFrameQuality") = demod.intLastRcvdFrameQuality
                    If frameType = -1 Then
                        State = ReceiveState.SearchingForLeader : demod.ClearAllMixedSamples() : discard()
                    Else
                        samplesToComplete = info.SamplesToComplete(CByte(frameType))
                        State = ReceiveState.AcquireFrame
                    End If
                End If
                If State = ReceiveState.AcquireFrame Then
                    demod.MixNCOFilter(rcvd, rptr, offsetHz)
                    If (demod.intFilteredMixedSamples.Length - demod.intMFSReadPtr) >= samplesToComplete + 240 Then
                        Dim data(-1) As Byte
                        Dim e = ev(block, "decode")
                        e("mfsReadPtr") = demod.intMFSReadPtr : e("filteredLength") = demod.intFilteredMixedSamples.Length
                        e("filteredSha") = filtered()
                        Dim ok = demod.DecodeFrame(frameType, data)
                        e("ok") = ok : e("dataHex") = Hex(data) : e("lastRcvdFrameQuality") = demod.intLastRcvdFrameQuality
                        State = ReceiveState.SearchingForLeader : demod.ClearAllMixedSamples() : discard()
                    End If
                End If
            Loop While False
            block += 1
        Next
        Return events
    End Function

    Friend Function Run(outFile As String, wavs As IEnumerable(Of String), leaderMs As Integer) As Integer
        Dim files As New List(Of Object)
        Dim mismatches = 0
        For Each wav In wavs
            Dim samples = Program.ReadWav(wav)
            Dim events = TraceSamples(samples, leaderMs)
            ' The replay must agree with ProcessNewSamples.
            Dim real = Program.DecodeSamples(samples, leaderMs)
            Dim decodes = events.Cast(Of Dictionary(Of String, Object)).Where(Function(e) CStr(e("event")) = "decode").ToList()
            Dim agree = decodes.Count = real.Frames AndAlso (decodes.Count = 0 OrElse CBool(decodes.Last()("ok")) = real.DecodeOK)
            If Not agree Then
                mismatches += 1
                Console.Error.WriteLine($"MISMATCH {Path.GetFileName(wav)}: replay {decodes.Count} decodes, ProcessNewSamples {real.Frames} frames ok={real.DecodeOK}")
            End If
            files.Add(New Dictionary(Of String, Object) From {
                {"file", Path.GetFileName(Path.GetDirectoryName(wav)) & "/" & Path.GetFileName(wav)},
                {"events", events}})
        Next
        File.WriteAllText(outFile, Json.Serialize(New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness trace on " & Program.RuntimeDescription()},
            {"upstreamCommit", Program.UpstreamCommit()},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
            {"notes", "Receive path of ProcessNewSamples (FEC, unconnected) replayed on upstream's DemodulateDecode12K, 1024-sample blocks, 0.5 s of silence before and 1 s after the WAV. block = capture block index (0-based) in which the event happened. offsetBits = dblOffsetHz as IEEE-754 bits. filteredSha = SHA-256 of intFilteredMixedSamples (Int32 little-endian) at that moment. mfsReadPtr = intMFSReadPtr after the stage (before DecodeFrame for decode)."},
            {"files", files}}, indent:=True) & vbLf)
        Console.WriteLine($"{files.Count} files traced, {mismatches} disagree with ProcessNewSamples")
        Return If(mismatches = 0, 0, 1)
    End Function
End Module
