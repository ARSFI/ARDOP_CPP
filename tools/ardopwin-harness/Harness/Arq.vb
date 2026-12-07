' arq-script: what ARDOP_Win's ARQ engine does with a scripted exchange.
'
' One upstream TNC is fed decoded frames directly (ProcessRcvdARQFrame, by
' reflection, with the demodulator's measurements set first), host actions
' (ARQCALL, data, DISCONNECT, BREAK, ABORT) and "next" (GetNextFrame, as
' MainPoll calls it when a playback ends).  After every step the harness
' records the host commands and the frames SendFrame was given (name,
' SHA-256 of the Int32 samples, delay) since the previous step, and the
' protocol's state.  The DSP is bypassed, so this checks the protocol logic
' and the frames it builds; the receive path has its own vectors.
'
' VB's Rnd is per process; each case resets it to its initial seed (by
' reflection on ProjectData), so every case starts from Rnd's first value
' like a fresh ARDOP_Win.  Also: bandwidth negotiation for every
' ARQBandwidth setting and ConReq type, and GenerateSessionID.
Imports System.IO
Imports System.Reflection
Imports System.Security.Cryptography

Module Arq
    Private Const Flags As BindingFlags = BindingFlags.Instance Or BindingFlags.NonPublic Or BindingFlags.Public

    Private Function Field(o As Object, name As String) As Object
        Return o.GetType().GetField(name, Flags).GetValue(o)
    End Function

    Private Sub SetField(o As Object, name As String, value As Object)
        o.GetType().GetField(name, Flags).SetValue(o, value)
    End Sub

    Private Function CallPrivate(o As Object, name As String, ParamArray args As Object()) As Object
        Return o.GetType().GetMethod(name, Flags).Invoke(o, args)
    End Function

    Private Sub ResetRnd()
        Dim pdType = GetType(Microsoft.VisualBasic.VBMath).Assembly.GetType("Microsoft.VisualBasic.CompilerServices.ProjectData")
        Dim pd = pdType.GetMethod("GetProjectData", BindingFlags.Static Or BindingFlags.NonPublic Or BindingFlags.Public).Invoke(Nothing, Nothing)
        pd.GetType().GetField("m_rndSeed", Flags).SetValue(pd, &H50000)
    End Sub

    Private Function Sha(samples As Int32()) As String
        Dim bytes(samples.Length * 4 - 1) As Byte
        For i As Integer = 0 To samples.Length - 1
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

    Private Function Hex(b As Byte()) As String
        Return BitConverter.ToString(b).Replace("-", "")
    End Function

    ' Deterministic payload: byte i of seed s is (29 i + 13 s + 3) Mod 256.
    Private Function Payload(seed As Integer, length As Integer) As Byte()
        Dim b(length - 1) As Byte
        For i As Integer = 0 To length - 1
            b(i) = CByte((29 * i + 13 * seed + 3) Mod 256)
        Next
        Return b
    End Function

    ' ---- A scripted case ---------------------------------------------------

    Private Class Runner
        Public Tnc As ARDOP_Win1.Main
        Public P As ARDOPprotocol
        Public Steps As New List(Of Object)
        Private cmdSeen As Integer = 0
        Private frameSeen As Integer = 0
        Private dataSeen As Integer = 0
        Private info As New FrameInfo()

        Public Sub New(callsign As String, arqBandwidth As String, tuningRange As Integer)
            Tnc = Program.NewTnc(160)
            MCB.Callsign = callsign
            MCB.ARQBandwidth = arqBandwidth
            MCB.ProtocolMode = "ARQ"
            MCB.TuningRange = CShort(tuningRange)
            P = Tnc.objProtocol
            P.SetARDOPProtocolState(ProtocolState.DISC)
            P.ClearDataToSend()
            ResetRnd()
            Tnc.objHI.Commands.Clear()
            Tnc.objHI.DataBlocks.Clear()
        End Sub

        Public Function Code(name As String) As Integer
            Return info.FrameCode(name)
        End Function

        Private Sub Record(stepInfo As Dictionary(Of String, Object), result As Object)
            Dim cmds As New List(Of Object)
            For i As Integer = cmdSeen To Tnc.objHI.Commands.Count - 1
                cmds.Add(Tnc.objHI.Commands(i))
            Next
            cmdSeen = Tnc.objHI.Commands.Count
            Dim frames As New List(Of Object)
            For i As Integer = frameSeen To Tnc.SentFrames.Count - 1
                frames.Add(New Dictionary(Of String, Object) From {
                    {"name", Tnc.SentFrameNames(i)}, {"sha", Sha(Tnc.SentFrames(i))}, {"delay", Tnc.SentFrameDelays(i)}})
            Next
            frameSeen = Tnc.SentFrames.Count
            Dim blocks As New List(Of Object)
            For i As Integer = dataSeen To Tnc.objHI.DataBlocks.Count - 1
                blocks.Add(Hex(Tnc.objHI.DataBlocks(i)))
            Next
            dataSeen = Tnc.objHI.DataBlocks.Count
            stepInfo("hostData") = blocks
            stepInfo("result") = result
            stepInfo("commands") = cmds
            stepInfo("frames") = frames
            stepInfo("state") = P.GetARDOPProtocolState.ToString.ToUpper
            stepInfo("arqState") = CInt(P.ARQState)
            stepInfo("interval") = P.intFrameRepeatInterval
            stepInfo("repeat") = CBool(Field(P, "blnEnbARQRpt"))
            stepInfo("connected") = P.Connected
            stepInfo("pending") = P.Pending
            stepInfo("framePending") = Tnc.blnFramePending
            stepInfo("sessionId") = CInt(stcConnection.bytSessionID)
            stepInfo("sessionBw") = stcConnection.intSessionBW
            stepInfo("calcLeader") = stcConnection.intCalcLeader
            stepInfo("frameType") = CInt(CByte(Field(P, "bytCurrentFrameType")))
            stepInfo("avgQuality") = CInt(Field(P, "intAvgQuality"))
            stepInfo("rmtLeaderMeas") = CInt(Field(P, "intRmtLeaderMeas"))
            stepInfo("queued") = P.DataToSend
            Steps.Add(stepInfo)
        End Sub

        ' A frame received.  Quality, leader and remote leader are what the
        ' demodulator leaves for ProcessRcvdARQFrame to read.
        Public Sub Rx(frameType As Integer, ok As Boolean, Optional data As Byte() = Nothing,
                      Optional caller As String = "", Optional target As String = "", Optional timingMs As Integer = -1,
                      Optional quality As Integer = 80, Optional leaderMs As Integer = 300, Optional rmtLeaderMs As Integer = 150)
            Dim bytData As Byte()
            If frameType >= &H31 And frameType <= &H38 Then
                bytData = If(ok, GetBytes(caller & " " & target), New Byte() {})
            ElseIf frameType >= &H39 And frameType <= &H3C Then
                bytData = If(ok, New Byte() {CByte(timingMs / 10)}, New Byte() {})
            ElseIf data IsNot Nothing Then
                bytData = data
            Else
                bytData = New Byte() {}
            End If
            Tnc.objDemod.intLastRcvdFrameQuality = quality
            Tnc.objDemod.intLeaderRcvdMs = leaderMs
            Tnc.objDemod.intRmtLeaderMeasure = rmtLeaderMs
            CallPrivate(P, "ProcessRcvdARQFrame", frameType, bytData, ok)
            Record(New Dictionary(Of String, Object) From {
                {"op", "rx"}, {"type", frameType}, {"ok", ok}, {"data", Hex(If(data, New Byte() {}))},
                {"caller", caller}, {"target", target}, {"timingMs", timingMs},
                {"quality", quality}, {"leaderMs", leaderMs}, {"rmtLeaderMs", rmtLeaderMs}}, Nothing)
        End Sub

        Public Sub NextFrame()
            Dim more = P.GetNextFrame()
            Record(New Dictionary(Of String, Object) From {{"op", "next"}}, more)
        End Sub

        Public Sub Queue(seed As Integer, length As Integer)
            P.AddDataToDataToSend(Payload(seed, length))
            Record(New Dictionary(Of String, Object) From {{"op", "queue"}, {"seed", seed}, {"length", length}}, Nothing)
        End Sub

        Public Sub CallTarget(target As String)
            Dim ok = P.SendARQConnectRequest(MCB.Callsign, target)
            Record(New Dictionary(Of String, Object) From {{"op", "call"}, {"target", target}}, ok)
        End Sub

        ' The host DISCONNECT command (HostInterface): only in IDLE, IRS, ISS, IRStoISS.
        Public Sub Disconnect()
            Dim s = P.GetARDOPProtocolState
            Dim accepted = (s = ProtocolState.IDLE Or s = ProtocolState.IRS Or s = ProtocolState.ISS Or s = ProtocolState.IRStoISS)
            If accepted Then P.blnARQDisconnect = True
            Record(New Dictionary(Of String, Object) From {{"op", "disconnect"}}, accepted)
        End Sub

        Public Sub BreakCmd()
            P.Break()
            Record(New Dictionary(Of String, Object) From {{"op", "break"}}, Nothing)
        End Sub

        Public Sub AbortCmd()
            P.Abort()
            Record(New Dictionary(Of String, Object) From {{"op", "abort"}}, Nothing)
        End Sub

        Public Function Finish(name As String, callsign As String, bw As String, tuningRange As Integer) As Dictionary(Of String, Object)
            ' Stop the protocol's timers so they cannot fire into a later case.
            For Each t In {"tmrSendTimeout", "tmrIRSPendingTimeout", "tmrFinalID", "tmrPollOBQueue"}
                CType(P.GetType().GetProperty(t, Flags).GetValue(P, Nothing), Timers.Timer).Stop()
            Next
            Return New Dictionary(Of String, Object) From {
                {"name", name}, {"callsign", callsign}, {"arqBandwidth", bw}, {"tuningRange", tuningRange},
                {"conReqRepeats", MCB.ARQConReqRepeats}, {"steps", Steps}}
        End Function
    End Class

    ' ---- The cases ----------------------------------------------------------

    ' The IRS side of a session: answer a call (twice), confirm, data with
    ' duplicates and failures, IDLE, a BREAK turnover, then the DISC.
    Private Function IrsSession() As Dictionary(Of String, Object)
        Dim r As New Runner("K1ABC", "500MAX", 100)
        r.Rx(&H32, True, caller:="W1AW", target:="K1ABC", leaderMs:=420, quality:=81)
        r.NextFrame()
        r.Rx(&H32, True, caller:="W1AW", target:="K1ABC", leaderMs:=380, quality:=77)   ' the ISS missed our ConAck
        r.Rx(&H3A, True, timingMs:=300, quality:=85)                                     ' ConAck500
        r.NextFrame()
        Dim e = r.Code("4PSK.500.100.E"), o = r.Code("4PSK.500.100.O")
        r.Rx(o, True, data:=Payload(1, 64), quality:=90, rmtLeaderMs:=170)
        r.Rx(o, True, data:=Payload(1, 64), quality:=88)                                  ' a repeat: ACK, not to the host
        r.Rx(e, False, quality:=40)                                                      ' NAK
        r.Rx(e, True, data:=Payload(2, 100), quality:=86)
        r.Rx(e, False, quality:=45)                                                      ' already ACKed: ACK again
        r.Rx(&H3A, True, timingMs:=280, quality:=83)                                     ' a late ConAck repeat
        r.Rx(&H24, True, quality:=95)                                                    ' IDLE, nothing to send: ACK
        r.Queue(5, 150)
        r.Rx(&H24, True, quality:=95)                                                    ' IDLE with data: BREAK, IRStoISS
        r.NextFrame()
        r.Rx(o, True, data:=Payload(3, 10))                                              ' still data: BREAK again
        r.Rx(&HE0 + 25, True, quality:=92)                                               ' ACK: now the ISS
        r.NextFrame()
        r.Rx(&HE0 + 30, True, quality:=93)
        r.Rx(&HE0 + 30, True, quality:=93)
        r.Rx(&HE0 + 30, True, quality:=93)
        r.NextFrame()
        r.Rx(&H23, True)                                                                 ' BREAK from IDLE
        r.Rx(e, True, data:=Payload(4, 30), quality:=91)
        r.Rx(&H29, True)                                                                 ' DISC: END
        r.NextFrame()
        r.Rx(&H29, True)                                                                 ' a repeated DISC from DISC: END
        Return r.Finish("irs-session", "K1ABC", "500MAX", 100)
    End Function

    ' The ISS side: call, ConReq repeats, ConAck, then a long transfer with
    ' a quality pattern that shifts up and down, IDLE, BREAK, DISCONNECT.
    Private Function IssSession(bw As String, tuningRange As Integer, conAck As Integer, bytes As Integer) As Dictionary(Of String, Object)
        Dim r As New Runner("W1AW", bw, tuningRange)
        r.Queue(7, bytes)
        r.CallTarget("K1ABC")
        r.NextFrame()
        r.NextFrame()
        r.Rx(conAck, True, timingMs:=250, quality:=88, leaderMs:=310)
        r.NextFrame()
        r.Rx(&HE0 + 28, True, quality:=90, rmtLeaderMs:=180)
        For i As Integer = 0 To 59
            If r.P.GetARDOPProtocolState <> ProtocolState.ISS Then Exit For
            Dim k = (i * 7) Mod 10
            If i Mod 11 = 3 Then r.NextFrame()                         ' sometimes a repeat first
            If k < 2 Or (i >= 20 And i < 24) Then
                r.Rx((i * 3) Mod 20, True, quality:=60)                ' NAK, quality 38 + 2 q
            Else
                r.Rx(&HE0 + 16 + (i * 5) Mod 16, True, quality:=91)    ' ACK
            End If
        Next
        r.NextFrame()
        r.Rx(&H23, True, quality:=89)                                 ' BREAK: become the IRS
        Dim odd = CInt(CByte(Field(r.P, "bytCurrentFrameType"))) Or 1
        r.Rx(odd, True, data:=Payload(8, 40), quality:=87)
        r.Rx(odd Xor 1, False, quality:=30)                           ' NAK
        r.Disconnect()
        r.Rx(odd Xor 1, True, data:=Payload(9, 40), quality:=87)     ' DISCONNECT pending: DISC instead
        For i As Integer = 1 To 6
            r.NextFrame()                                             ' DISC repeats, then give up
        Next
        Return r.Finish("iss-" & bw.ToLower() & If(tuningRange = 0, "-fm", ""), "W1AW", bw, tuningRange)
    End Function

    ' DISCONNECT from the ISS while sending; the IRS answers END.
    Private Function IssDisconnect() As Dictionary(Of String, Object)
        Dim r As New Runner("W1AW", "500MAX", 100)
        r.Queue(11, 300)
        r.CallTarget("K1ABC")
        r.Rx(&H3A, True, timingMs:=200, quality:=86, leaderMs:=250)
        r.Rx(&HE0 + 26, True, quality:=90, rmtLeaderMs:=140)
        r.Rx(&HE0 + 27, True, quality:=90)
        r.Disconnect()
        r.Rx(&HE0 + 27, True, quality:=90)                            ' DISC instead of data
        r.NextFrame()
        r.NextFrame()
        r.Rx(&H2C, True, quality:=90)                                 ' END: ID, DISC
        r.NextFrame()
        Return r.Finish("iss-disconnect", "W1AW", "500MAX", 100)
    End Function

    ' The IRS rejects the call: ConRejBW (0x2E) or ConRejBusy (0x2D).
    Private Function IssRejected(reply As Integer) As Dictionary(Of String, Object)
        Dim r As New Runner("W1AW", "2000FORCED", 100)
        r.CallTarget("K1ABC")
        r.NextFrame()
        r.Rx(reply, True, quality:=80)
        r.NextFrame()
        r.NextFrame()
        Return r.Finish(If(reply = &H2E, "iss-rejected-bw", "iss-rejected-busy"), "W1AW", "2000FORCED", 100)
    End Function

    ' No answer: ConReq repeats run out.
    Private Function IssGivesUp() As Dictionary(Of String, Object)
        Dim r As New Runner("W1AW", "500MAX", 100)
        MCB.ARQConReqRepeats = 3
        r.CallTarget("K1ABC")
        For i As Integer = 1 To 4
            r.NextFrame()
        Next
        r.Rx(&H3A, True, timingMs:=200)                               ' too late: ignored in DISC
        Return r.Finish("iss-gives-up", "W1AW", "500MAX", 100)
    End Function

    ' DISCONNECT while calling cancels the call (CancelPendingARQConnection).
    Private Function IssCancel() As Dictionary(Of String, Object)
        Dim r As New Runner("W1AW", "500MAX", 100)
        r.Queue(12, 50)
        r.CallTarget("K1ABC")
        r.NextFrame()
        r.Disconnect()
        r.NextFrame()
        r.Disconnect()                                                ' DISC: ignored
        Return r.Finish("iss-cancel", "W1AW", "500MAX", 100)
    End Function

    ' The IRS in DISC: incompatible bandwidth, calls to others, monitored
    ' traffic, LISTEN off, a ConReq to another station while answering one.
    Private Function IrsOthers() As Dictionary(Of String, Object)
        Dim r As New Runner("K1ABC", "500FORCED", 100)
        r.Rx(&H38, True, caller:="W1AW", target:="K1ABC")            ' ConReq2000F: ConRejBW
        r.NextFrame()
        r.Rx(&H32, True, caller:="W1AW", target:="N0CALL")           ' not to me: CANCELPENDING, shown
        r.Rx(&H32, True, caller:="W1AW", target:="N0CALL")           ' shown once
        r.Rx(&H30, True, data:=GetBytes("ID:W1AW [FN31pr]: "))       ' monitored ID
        r.Rx(r.Code("4PSK.500.100.E"), True, data:=Payload(13, 20))   ' monitored data
        r.Rx(r.Code("4PSK.500.100.E"), True, data:=Payload(13, 20))   ' the same again: not shown
        r.Rx(&H32, False, caller:="W1AW", target:="K1ABC")           ' failed decode: nothing
        r.Rx(&H32, True, caller:="W1AW", target:="K1ABC", leaderMs:=500)
        r.Rx(&H32, True, caller:="G4XYZ", target:="N0CALL")          ' another call: ignored
        r.Rx(&HE0 + 20, True)                                         ' not a ConAck: nothing
        r.AbortCmd()                                                  ' IRS: DISC at once
        r.Rx(&H29, True)                                              ' DISC from DISC: END with the last ID
        Return r.Finish("irs-others", "K1ABC", "500FORCED", 100)
    End Function

    Friend Function Write(outFile As String) As Integer
        Dim cases As New List(Of Object)
        cases.Add(IrsSession())
        For Each c In {New Object() {"200MAX", 100, &H39, 600}, New Object() {"500MAX", 100, &H3A, 1500},
                       New Object() {"1000MAX", 100, &H3B, 3000}, New Object() {"2000MAX", 100, &H3C, 6000},
                       New Object() {"2000MAX", 0, &H3C, 6000}}
            cases.Add(IssSession(CStr(c(0)), CInt(c(1)), CInt(c(2)), CInt(c(3))))
        Next
        cases.Add(IssDisconnect())
        cases.Add(IssRejected(&H2E))
        cases.Add(IssRejected(&H2D))
        cases.Add(IssGivesUp())
        cases.Add(IssCancel())
        cases.Add(IrsOthers())

        ' IRSNegotiateBW for every setting and ConReq type.
        Dim negotiation As New List(Of Object)
        For Each bw In {"200MAX", "500MAX", "1000MAX", "2000MAX", "200FORCED", "500FORCED", "1000FORCED", "2000FORCED"}
            Dim tnc = Program.NewTnc(160)
            MCB.ARQBandwidth = bw
            For t As Integer = &H31 To &H38
                stcConnection.intSessionBW = 0
                Dim reply = CInt(CallPrivate(tnc.objProtocol, "IRSNegotiateBW", t))
                negotiation.Add(New Dictionary(Of String, Object) From {
                    {"arqBandwidth", bw}, {"conReq", t}, {"reply", reply}, {"sessionBw", stcConnection.intSessionBW}})
            Next
        Next

        Dim ids As New List(Of Object)
        For Each pair In {New String() {"W1AW", "K1ABC"}, New String() {"K1ABC", "W1AW"}, New String() {"w1aw", " k1abc "},
                          New String() {"N0CALL-7", "VK2ABC-15"}, New String() {"G4XYZ", "CQ"}, New String() {"KE7XYZ-1", "W1AW-10"},
                          New String() {"AA", "BB"}, New String() {"", ""}}
            ids.Add(New Dictionary(Of String, Object) From {
                {"caller", pair(0)}, {"target", pair(1)}, {"sessionId", CInt(GenerateSessionID(pair(0), pair(1)))}})
        Next

        File.WriteAllText(outFile, Json.Serialize(New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness arq-script on " & Program.RuntimeDescription()},
            {"upstreamCommit", Program.UpstreamCommit()},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
            {"notes", "Each case is a fresh TNC in DISC (MCB as InitializeFromIni, LeaderLength 160, TrailerLength 0, ProtocolMode ARQ, the case's Callsign, ARQBandwidth, TuningRange), VB Rnd reset to its initial seed. After each step also the data blocks sent to the host (hex). Steps: rx = ProcessRcvdARQFrame(type, data, ok) with the demodulator's intLastRcvdFrameQuality, intLeaderRcvdMs, intRmtLeaderMeasure set to quality, leaderMs, rmtLeaderMs first (ConReq data = caller & "" "" & target, ConAck data = timing / 10); next = GetNextFrame (result = its return); queue = AddDataToDataToSend(byte i = (29 i + 13 seed + 3) mod 256); call = SendARQConnectRequest(Callsign, target); disconnect = the host DISCONNECT command (result = accepted); break = Break; abort = Abort. After each step: the host commands and SendFrame calls since the previous step (sha = SHA-256 of the samples as Int32 LE) and the protocol's state. The shim's KeyPTT sends no PTT commands; SoundIsPlaying is always False."},
            {"cases", cases}, {"negotiation", negotiation}, {"sessionIds", ids}}, indent:=False) & vbLf)
        Console.WriteLine($"{cases.Count} ARQ cases, {negotiation.Count} negotiations, {ids.Count} session IDs")
        Return 0
    End Function
End Module
