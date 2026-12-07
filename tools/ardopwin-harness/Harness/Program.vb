' ardopwin-harness: drives the unmodified ARDOP_Win 1.0.2.9 encoder and
' receiver headless.
'
'   generate <outdir> [--leader-ms N]   write one WAV + JSON per classic frame
'                                       and check each decodes back through
'                                       ARDOP_Win's own receiver
'   decode <file.wav>...                run WAVs (from any implementation)
'                                       through ARDOP_Win's receiver and
'                                       print one JSON result per file
'   generate-noisy <outdir>             frames with upstream's pink noise
'                                       around each decode threshold
'                                       (Noisy.vb)
'   trace <out.json> <file.wav>...      the receive path stage by stage
'                                       (Trace.vb)
'   rs-table <out.json>                 ReedSoloman8.RSDecode on corrupted
'                                       codewords (RsTable.vb)
'   encode-table <out.json>             ARDOP_Win's byte encoders on edge
'                                       cases (EncodeTable.vb)
'
' Frames are encoded exactly as ARDOPprotocol.GetNextFECFrame does for
' repeated FEC frames (EncodeFSKData / EncodePSK_QAM, then Mod4FSKData,
' Mod4FSK600BdData, ModPSK or ModQAM), and control frames as the ARQ code
' does (Encode*, then Mod4FSKData).  The unconnected session ID &HFF is used
' so that a receiver in DISC decodes every frame.

Imports System.IO
Imports System.Security.Cryptography
Imports System.Text

Module Program
    Friend Const SampleRate As Integer = 12000
    Friend Const UnconnectedSessionID As Byte = &HFF

    Friend Class FrameCase
        Public Name As String
        Public FrameType As Byte
        Public Kind As String
        Public Payload As Byte()          ' application payload (data frames) or Nothing
        Public Encoded As Byte()          ' bytes handed to the modulator
        Public Samples As Int32()
        Public Parameters As New Dictionary(Of String, Object)
        Public Note As String = ""         ' appended to the sidecar notes
    End Class

    Friend Class DecodeResult
        Public FrameName As String = ""
        Public DecodeOK As Boolean
        Public StatusText As String = ""
        Public Quality As Integer = -1
        Public LastRcvdFrameQuality As Integer = -1
        Public HostData As New List(Of String)
        Public HostCommands As New List(Of String)
        Public Frames As Integer
    End Class

    Function Main(args As String()) As Integer
        If args.Length = 0 Then Return Usage()
        ' ARDOP_HARNESS_LOG=1 echoes upstream's debug and exception log to stderr.
        Logs.Echo = Environment.GetEnvironmentVariable("ARDOP_HARNESS_LOG") = "1"
#If NET Then
        ' Upstream's debug logging calls Chr() on bytes 128-255 (GetString of
        ' encoded frames), which needs the ANSI code page: .NET Framework has
        ' it built in, .NET (Core) throws without this provider.
        System.Text.Encoding.RegisterProvider(System.Text.CodePagesEncodingProvider.Instance)
#End If
        Try
            Select Case args(0)
                Case "generate"
                    If args.Length < 2 Then Return Usage()
                    Dim leaderMs As Integer = 240
                    For i As Integer = 2 To args.Length - 1
                        If args(i) = "--leader-ms" AndAlso i + 1 < args.Length Then leaderMs = Integer.Parse(args(i + 1))
                    Next
                    Return Generate(args(1), leaderMs)
                Case "decode"
                    If args.Length < 2 Then Return Usage()
                    For i As Integer = 1 To args.Length - 1
                        Dim samples = ReadWav(args(i))
                        Dim result = DecodeSamples(samples)
                        Console.WriteLine(Json.Serialize(New Dictionary(Of String, Object) From {
                            {"file", Path.GetFileName(args(i))},
                            {"decoded", result.Frames > 0},
                            {"frames", result.Frames},
                            {"frameName", result.FrameName},
                            {"decodeOK", result.DecodeOK},
                            {"quality", result.Quality},
                            {"lastRcvdFrameQuality", result.LastRcvdFrameQuality},
                            {"statusText", result.StatusText},
                            {"hostData", result.HostData}}))
                    Next
                    Return 0
                Case "generate-noisy"
                    If args.Length < 2 Then Return Usage()
                    Return Noisy.GenerateNoisy(args(1), 240)
                Case "trace"
                    If args.Length < 3 Then Return Usage()
                    Return Trace.Run(args(1), args.Skip(2), 240)
                Case "rs-table"
                    If args.Length < 2 Then Return Usage()
                    Return RsTable.Write(args(1), UpstreamCommit(), RuntimeDescription())
                Case "busy-table"
                    If args.Length < 3 Then Return Usage()
                    Return Busy.Write(args(1), args(2))
                Case "fec-table"
                    If args.Length < 2 Then Return Usage()
                    Return Fec.Write(args(1))
                Case "arq-script"
                    If args.Length < 2 Then Return Usage()
                    Return Arq.Write(args(1))
                Case "host-script"
                    If args.Length < 2 Then Return Usage()
                    Return Host.HostScript(args(1))
                Case "encode-table"
                    If args.Length < 2 Then Return Usage()
                    Return EncodeTable.Write(NewTnc(240), args(1), UpstreamCommit(), RuntimeDescription())
                Case Else
                    Return Usage()
            End Select
        Catch ex As Exception
            Console.Error.WriteLine("ardopwin-harness: " & ex.ToString())
            Return 1
        End Try
    End Function

    Private Function Usage() As Integer
        Console.Error.WriteLine("usage: ardopwin-harness generate <outdir> [--leader-ms N]")
        Console.Error.WriteLine("       ardopwin-harness decode <file.wav>...")
        Console.Error.WriteLine("       ardopwin-harness generate-noisy <outdir>")
        Console.Error.WriteLine("       ardopwin-harness busy-table <vectordir> <out.json>")
        Console.Error.WriteLine("       ardopwin-harness encode-table <out.json>")
        Console.Error.WriteLine("       ardopwin-harness fec-table <out.json>")
        Console.Error.WriteLine("       ardopwin-harness arq-script <out.json>")
        Console.Error.WriteLine("       ardopwin-harness host-script <out.json>")
        Console.Error.WriteLine("       ardopwin-harness rs-table <out.json>")
        Console.Error.WriteLine("       ardopwin-harness trace <out.json> <file.wav>...")
        Return 2
    End Function

    ' ---- Modem settings ---------------------------------------------------

    ' ARDOP_Win's InitializeFromIni defaults (Main.vb, 1.0.2.9), except the
    ' leader length, which the caller chooses.
    Private Sub ApplyDefaults(leaderMs As Integer)
        MCB.Callsign = "W1AW"
        MCB.GridSquare = "FN31pr"
        MCB.DebugLog = True
        MCB.CommandTrace = False
        MCB.LeaderLength = CShort(leaderMs)
        MCB.TrailerLength = 0
        MCB.ARQBandwidth = "500MAX"
        MCB.ProtocolMode = "FEC"
        MCB.DriveLevel = 90
        MCB.Squelch = 5
        MCB.BusyDet = 5
        MCB.AccumulateStats = True
        MCB.TuningRange = 100
        MCB.FECRepeats = 2
        MCB.FECMode = "4PSK.500.100"
        MCB.FECId = True
        MCB.CWID = True
        MCB.ARQConReqRepeats = 5
        MCB.ARQTimeout = 120
        MCB.SlowCPU = False
        MCB.EnablePingAck = True
        stcConnection.bytSessionID = UnconnectedSessionID
    End Sub

    Friend Function NewTnc(leaderMs As Integer) As ARDOP_Win1.Main
        ApplyDefaults(leaderMs)
        queTNCStatus.Clear()
        ' The receive state is a global (Globals.State).  A fresh ARDOP_Win
        ' process starts searching for a leader; without this reset each run
        ' would start wherever the previous one stopped.
        State = ReceiveState.SearchingForLeader
        Dim tnc As New ARDOP_Win1.Main()
        stcConnection.bytSessionID = UnconnectedSessionID
        Return tnc
    End Function

    ' ---- Frame catalogue --------------------------------------------------

    Private Function DeterministicPayload(frameType As Byte, length As Integer) As Byte()
        ' xorshift32 seeded by frame type, so every run produces the same bytes.
        Dim state As UInteger = &H9E3779B9UI Xor (CUInt(frameType) * &H1000193UI)
        Dim bytes(length - 1) As Byte
        For i As Integer = 0 To length - 1
            state = state Xor (state << 13)
            state = state Xor (state >> 17)
            state = state Xor (state << 5)
            bytes(i) = CByte(state And &HFFUI)
        Next
        Return bytes
    End Function

    Friend Function BuildCases(tnc As ARDOP_Win1.Main, leaderMs As Integer) As List(Of FrameCase)
        Dim cases As New List(Of FrameCase)
        Dim info As New FrameInfo()
        Dim name As String = ""

        ' Data frames, encoded as GetNextFECFrame encodes repeated frames.
        For t As Integer = 0 To 255
            Dim ft As Byte = CByte(t)
            If Not info.IsDataFrame(ft) Then Continue For
            Dim blnOdd As Boolean, intNumCar, intBaud, intDataLen, intRSLen As Integer
            Dim strMod As String = "", strType As String = ""
            If Not info.FrameInfo(ft, blnOdd, intNumCar, strMod, intBaud, intDataLen, intRSLen, strType) Then Continue For
            Dim payload = DeterministicPayload(ft, intDataLen * intNumCar)
            Dim c As New FrameCase With {.Name = info.Name(ft), .FrameType = ft, .Kind = "data", .Payload = payload}
            Dim data As Byte() = CType(payload.Clone(), Byte())
            If strMod = "4FSK" Then
                c.Encoded = tnc.objMod.EncodeFSKData(ft, data, name)
            Else
                c.Encoded = tnc.objMod.EncodePSK_QAM(ft, data, name)
            End If
            c.Samples = ModulateData(tnc, ft, strMod, c.Encoded)
            c.Parameters("modulation") = strMod
            c.Parameters("carriers") = intNumCar
            c.Parameters("baud") = intBaud
            c.Parameters("dataLength") = intDataLen
            c.Parameters("rsLength") = intRSLen
            cases.Add(c)

            ' Reed-Solomon blocks: one per carrier (dataLen + 3 + rsLen bytes,
            ' corrects rsLen \ 2), except the 600-byte 600 baud frame, which
            ' EncodeFSKData splits into three blocks correcting rsLen \ 6 each.
            Dim blocks = If(intDataLen >= 600, 3, intNumCar)
            Dim correctable = If(intDataLen >= 600, intRSLen \ 6, intRSLen \ 2)
            ' The 600 baud demodulator already gets a few bytes wrong on a
            ' perfect channel (docs/PORTING.md), which uses up part of the RS
            ' margin, so for those frames the correctable variant has the most
            ' injected errors per block that ARDOP_Win still corrects.
            Dim fixedCase As FrameCase = Nothing
            For e As Integer = correctable To 1 Step -1
                Dim d = Damaged(tnc, c, strMod, blocks, e, "RS" & e, "rs-correctable")
                If intBaud <> 600 OrElse CorrectsTo(d, leaderMs) Then fixedCase = d : Exit For
            Next
            fixedCase.Parameters("nominalCorrectablePerBlock") = correctable
            If intBaud = 600 Then
                fixedCase.Note = $" 600 baud: the clean frame already decodes with residual byte errors, so the most injected errors per block ARDOP_Win corrects is {fixedCase.Parameters("byteErrorsPerBlock")}, not the nominal {correctable}."
            End If
            cases.Add(fixedCase)
            cases.Add(Damaged(tnc, c, strMod, blocks, correctable + 1, "RS" & (correctable + 1), "rs-excess"))
        Next

        ' Short control frames (2 bytes: type, type Xor session ID).
        For Each code As Byte In New Byte() {&H23, &H24, &H29, &H2C, &H2D, &H2E}
            Dim enc = tnc.objMod.Encode4FSKControl(code, name, UnconnectedSessionID)
            cases.Add(Control(tnc, info.Name(code), enc, "control"))
        Next
        For Each q As Integer In New Integer() {40, 60, 80, 100}
            Dim ack = tnc.objMod.EncodeDATAACK(q, name, UnconnectedSessionID)
            Dim c1 = Control(tnc, "DataACK_Q" & q, ack, "control")
            c1.Parameters("quality") = q
            cases.Add(c1)
            Dim nak = tnc.objMod.EncodeDATANAK(q, name, UnconnectedSessionID)
            Dim c2 = Control(tnc, "DataNAK_Q" & q, nak, "control")
            c2.Parameters("quality") = q
            cases.Add(c2)
        Next

        ' ID frame, connect requests, ConAck, Ping, PingAck.
        Dim id = Control(tnc, "IDFrame", tnc.objMod.Encode4FSKIDFrame("W1AW", "FN31pr", name), "special")
        id.Parameters("callsign") = "W1AW" : id.Parameters("gridSquare") = "FN31pr"
        cases.Add(id)
        For Each bw As String In New String() {"200M", "500M", "1000M", "2000M", "200F", "500F", "1000F", "2000F"}
            Dim enc = tnc.objMod.EncodeARQConRequest("W1AW", "K1ABC", bw, name)
            Dim c = Control(tnc, info.Name(enc(0)), enc, "special")
            c.Parameters("caller") = "W1AW" : c.Parameters("target") = "K1ABC" : c.Parameters("bandwidth") = bw
            cases.Add(c)
        Next
        For Each code As Byte In New Byte() {&H39, &H3A, &H3B, &H3C}
            Dim enc = tnc.objMod.EncodeConACKwTiming(code, 300, name, UnconnectedSessionID)
            Dim c = Control(tnc, info.Name(code), enc, "special")
            c.Parameters("receivedLeaderMs") = 300
            cases.Add(c)
        Next
        Dim ping = Control(tnc, "Ping", tnc.objMod.EncodePing("W1AW", "K1ABC", 1, name), "special")
        ping.Parameters("caller") = "W1AW" : ping.Parameters("target") = "K1ABC"
        cases.Add(ping)
        Dim pingAck = Control(tnc, "PingAck", tnc.objMod.EncodePingAck(&H3D, 10, 80, name), "special")
        pingAck.Parameters("snDb") = 10 : pingAck.Parameters("quality") = 80
        cases.Add(pingAck)
        Return cases
    End Function

    Private Function ModulateData(tnc As ARDOP_Win1.Main, ft As Byte, strMod As String, encoded As Byte()) As Int32()
        ' As GetNextFECFrame modulates repeated frames.
        If strMod = "4FSK" Then
            If ft >= &H7A And ft <= &H7D Then Return tnc.objMod.Mod4FSK600BdData(ft, encoded)
            Return tnc.objMod.Mod4FSKData(ft, encoded)
        ElseIf strMod = "16QAM" Then
            Return tnc.objMod.ModQAM(ft, encoded)
        End If
        Return tnc.objMod.ModPSK(ft, encoded)
    End Function

    ' A copy of a data frame with `errorsPerBlock` bytes corrupted in every
    ' RS block (spread across the block, XOR &H5A), modulated cleanly.
    Private Function Damaged(tnc As ARDOP_Win1.Main, clean As FrameCase, strMod As String, blocks As Integer,
                             errorsPerBlock As Integer, suffix As String, kind As String) As FrameCase
        Dim enc = CType(clean.Encoded.Clone(), Byte())
        Dim blockLen = (enc.Length - 2) \ blocks
        Dim positions As New List(Of Integer)
        For b As Integer = 0 To blocks - 1
            For k As Integer = 0 To errorsPerBlock - 1
                Dim at = 2 + b * blockLen + (k * blockLen) \ errorsPerBlock + 1
                enc(at) = enc(at) Xor CByte(&H5A)
                positions.Add(at)
            Next
        Next
        Dim c As New FrameCase With {
            .Name = clean.Name & "_" & suffix, .FrameType = clean.FrameType, .Kind = "data-" & kind,
            .Payload = clean.Payload, .Encoded = enc, .Samples = ModulateData(tnc, clean.FrameType, strMod, enc)}
        For Each kv In clean.Parameters
            c.Parameters(kv.Key) = kv.Value
        Next
        c.Parameters("rsBlocks") = blocks
        c.Parameters("byteErrorsPerBlock") = errorsPerBlock
        c.Parameters("corruptedOffsets") = positions
        Return c
    End Function

    Private Function CorrectsTo(c As FrameCase, leaderMs As Integer) As Boolean
        Dim d = DecodeSamples(c.Samples, leaderMs)
        Return d.Frames = 1 AndAlso d.DecodeOK AndAlso
            d.HostData.Contains(Hex(Encoding.ASCII.GetBytes("FEC").Concat(c.Payload).ToArray()))
    End Function

    Private Function Control(tnc As ARDOP_Win1.Main, name As String, encoded As Byte(), kind As String) As FrameCase
        If encoded Is Nothing Then Throw New InvalidOperationException("upstream encoder returned Nothing for " & name)
        Return New FrameCase With {
            .Name = name, .FrameType = encoded(0), .Kind = kind, .Encoded = encoded,
            .Samples = tnc.objMod.Mod4FSKData(encoded(0), encoded)}
    End Function

    ' ---- Receive ----------------------------------------------------------

    ' Feeds samples through ARDOPprotocol.ProcessNewSamples in 1024-sample
    ' capture blocks (as Main.vb's capture handler does), surrounded by
    ' silence, on a fresh TNC in DISC/FEC.
    Friend Function DecodeSamples(samples As Int32(), Optional leaderMs As Integer = 240) As DecodeResult
        Dim tnc = NewTnc(leaderMs)
        Dim padded As New List(Of Int32)
        padded.AddRange(New Int32(SampleRate \ 2 - 1) {})
        padded.AddRange(samples)
        padded.AddRange(New Int32(SampleRate - 1) {})
        Const Block As Integer = 1024
        For start As Integer = 0 To padded.Count - 1 Step Block
            Dim n = Math.Min(Block, padded.Count - start)
            Dim bytes(2 * n - 1) As Byte
            For i As Integer = 0 To n - 1
                Dim s As Short = CShort(Math.Max(-32768, Math.Min(32767, padded(start + i))))
                bytes(2 * i) = CByte(s And &HFF)
                bytes(2 * i + 1) = CByte((s >> 8) And &HFF)
            Next
            tnc.objProtocol.ProcessNewSamples(bytes)
        Next

        Dim result As New DecodeResult()
        For Each o As Object In queTNCStatus.ToArray()
            Dim st = DirectCast(o, Status)
            If st.ControlName = "lblRcvFrame" AndAlso (st.BackColor = Drawing.Color.LightGreen OrElse st.BackColor = Drawing.Color.LightSalmon) Then
                result.Frames += 1
                result.StatusText = st.Text
                result.DecodeOK = (st.BackColor = Drawing.Color.LightGreen)
            ElseIf st.ControlName = "lblQuality" AndAlso st.Text IsNot Nothing Then
                ' Posted by Main.Update4FSKConstellation / UpdatePhaseConstellation:
                ' "<mod> Quality: N" - the figure ARDOP_Win displays.
                Dim at = st.Text.LastIndexOf(":"c)
                Dim q As Integer
                If at >= 0 AndAlso Integer.TryParse(st.Text.Substring(at + 1).Trim(), q) Then result.Quality = q
            End If
        Next
        result.LastRcvdFrameQuality = tnc.objDemod.intLastRcvdFrameQuality
        For Each hostBlock In tnc.objHI.DataBlocks
            result.HostData.Add(Hex(hostBlock))
        Next
        result.HostCommands.AddRange(tnc.objHI.Commands)
        Dim firstSpace = result.StatusText.IndexOfAny(New Char() {" "c, "_"c})
        result.FrameName = If(firstSpace > 0, result.StatusText.Substring(0, firstSpace), result.StatusText)
        Return result
    End Function

    ' ---- Generate ---------------------------------------------------------

    Private Function Generate(outDir As String, leaderMs As Integer) As Integer
        Directory.CreateDirectory(outDir)
        Dim commit = UpstreamCommit()
        Dim tnc = NewTnc(leaderMs)
        Dim cases = BuildCases(tnc, leaderMs)
        Dim failures As Integer = 0
        Dim manifest As New List(Of Object)

        For Each c In cases
            Dim clipped = c.Samples.Count(Function(s) s > Short.MaxValue Or s < Short.MinValue)
            Dim fileBase = c.Name.Replace(".", "_")
            WriteWav(Path.Combine(outDir, fileBase & ".wav"), c.Samples)

            Dim decoded = DecodeSamples(c.Samples, leaderMs)
            Dim expectedHost As String = Nothing
            If c.Payload IsNot Nothing Then expectedHost = Hex(Encoding.ASCII.GetBytes("FEC").Concat(c.Payload).ToArray())
            Dim payloadOK = expectedHost Is Nothing OrElse decoded.HostData.Contains(expectedHost)
            Dim ok As Boolean
            If c.Kind = "data-rs-excess" Then
                ' Beyond RS capacity: whatever ARDOP_Win reports is the expectation,
                ' but it must never hand wrong data to the host as good data.
                ok = decoded.Frames = 1 AndAlso clipped = 0 AndAlso (Not decoded.DecodeOK OrElse payloadOK)
            Else
                ok = decoded.Frames = 1 AndAlso decoded.DecodeOK AndAlso payloadOK AndAlso clipped = 0
            End If
            If Not ok Then
                failures += 1
                Console.Error.WriteLine($"FAIL {c.Name}: frames={decoded.Frames} ok={decoded.DecodeOK} payload={payloadOK} clipped={clipped} status='{decoded.StatusText}'")
            End If

            Dim sidecar As New Dictionary(Of String, Object) From {
                {"formatVersion", 1},
                {"frameName", c.Name},
                {"frameType", CInt(c.FrameType)},
                {"kind", c.Kind},
                {"sessionIdentifier", CInt(UnconnectedSessionID)},
                {"payloadHex", If(c.Payload Is Nothing, "", Hex(c.Payload))},
                {"payloadLength", If(c.Payload Is Nothing, 0, c.Payload.Length)},
                {"encodedHex", Hex(c.Encoded)},
                {"sampleRate", SampleRate},
                {"sampleCount", c.Samples.Length},
                {"samplesSha256", SamplesHash(c.Samples)},
                {"leaderMs", leaderMs},
                {"parameters", c.Parameters},
                {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness on " & RuntimeDescription()},
                {"upstreamCommit", commit},
                {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
                {"expected", New Dictionary(Of String, Object) From {
                    {"decodeOK", decoded.DecodeOK},
                    {"statusText", decoded.StatusText},
                    {"quality", decoded.Quality},
                    {"lastRcvdFrameQuality", decoded.LastRcvdFrameQuality},
                    {"hostData", decoded.HostData}}},
                {"notes", "Frame samples only; decoders should add silence before and after. Expected values come from ARDOP_Win's own receiver (ProcessNewSamples, DISC, FEC mode)." & c.Note}}
            File.WriteAllText(Path.Combine(outDir, fileBase & ".json"),
                              Json.Serialize(sidecar, indent:=True) & vbLf)
            manifest.Add(New Dictionary(Of String, Object) From {
                {"file", fileBase}, {"frameType", CInt(c.FrameType)}, {"samples", c.Samples.Length},
                {"decodeOK", decoded.DecodeOK}, {"quality", decoded.Quality}})
            Console.WriteLine($"{If(ok, "ok  ", "FAIL")} {c.Name,-18} type=0x{c.FrameType:X2} samples={c.Samples.Length,6} Q={decoded.Quality,3} {decoded.StatusText}")
        Next
        Console.WriteLine($"{cases.Count} frames, {failures} failures")
        Return If(failures = 0, 0, 1)
    End Function

    Friend Function UpstreamCommit() As String
        Dim p = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "UPSTREAM_COMMIT")
        Return If(File.Exists(p), File.ReadAllText(p).Trim(), "unknown")
    End Function

    Friend Function RuntimeDescription() As String
#If NETFRAMEWORK Then
        Return ".NET Framework CLR " & Environment.Version.ToString() & " " & If(IntPtr.Size = 4, "x86", "x64") & " on " & Environment.OSVersion.ToString()
#Else
        Return Runtime.InteropServices.RuntimeInformation.FrameworkDescription & " " &
               Runtime.InteropServices.RuntimeInformation.ProcessArchitecture.ToString() & " on " &
               Runtime.InteropServices.RuntimeInformation.OSDescription
#End If
    End Function

    Friend Function SamplesHash(samples As Int32()) As String
        Dim bytes(samples.Length * 2 - 1) As Byte
        For i As Integer = 0 To samples.Length - 1
            Dim s As Short = CShort(Math.Max(-32768, Math.Min(32767, samples(i))))
            bytes(2 * i) = CByte(s And &HFF)
            bytes(2 * i + 1) = CByte((s >> 8) And &HFF)
        Next
        Using sha = SHA256.Create()
            Return Hex(sha.ComputeHash(bytes)).ToLowerInvariant()
        End Using
    End Function

    Friend Function Hex(bytes As Byte()) As String
        Dim sb As New StringBuilder(bytes.Length * 2)
        For Each b In bytes
            sb.Append(b.ToString("X2"))
        Next
        Return sb.ToString()
    End Function

    ' ---- WAV --------------------------------------------------------------

    Friend Sub WriteWav(path As String, samples As Int32())
        Using fs As New FileStream(path, FileMode.Create), w As New BinaryWriter(fs)
            Dim dataBytes = samples.Length * 2
            w.Write(Encoding.ASCII.GetBytes("RIFF")) : w.Write(36 + dataBytes) : w.Write(Encoding.ASCII.GetBytes("WAVE"))
            w.Write(Encoding.ASCII.GetBytes("fmt ")) : w.Write(16) : w.Write(CShort(1)) : w.Write(CShort(1))
            w.Write(SampleRate) : w.Write(SampleRate * 2) : w.Write(CShort(2)) : w.Write(CShort(16))
            w.Write(Encoding.ASCII.GetBytes("data")) : w.Write(dataBytes)
            For Each s In samples
                w.Write(CShort(Math.Max(-32768, Math.Min(32767, s))))
            Next
        End Using
    End Sub

    Friend Function ReadWav(path As String) As Int32()
        Dim b = File.ReadAllBytes(path)
        If b.Length < 12 OrElse Encoding.ASCII.GetString(b, 0, 4) <> "RIFF" Then Throw New InvalidDataException(path & ": not a WAV file")
        Dim offset = 12
        Dim rate = 0, channels = 0, bits = 0
        While offset + 8 <= b.Length
            Dim id = Encoding.ASCII.GetString(b, offset, 4)
            Dim size = BitConverter.ToInt32(b, offset + 4)
            Dim body = offset + 8
            If id = "fmt " Then
                channels = BitConverter.ToInt16(b, body + 2) : rate = BitConverter.ToInt32(b, body + 4) : bits = BitConverter.ToInt16(b, body + 14)
            ElseIf id = "data" Then
                If rate <> SampleRate OrElse channels <> 1 OrElse bits <> 16 Then Throw New InvalidDataException(path & ": need 12 kHz 16-bit mono")
                Dim n = Math.Min(size, b.Length - body) \ 2
                Dim samples(n - 1) As Int32
                For i As Integer = 0 To n - 1
                    samples(i) = BitConverter.ToInt16(b, body + 2 * i)
                Next
                Return samples
            End If
            offset = body + size + (size And 1)
        End While
        Throw New InvalidDataException(path & ": no data chunk")
    End Function
End Module
