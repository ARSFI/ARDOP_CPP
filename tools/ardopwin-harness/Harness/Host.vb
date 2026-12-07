' host-script: what ARDOP_Win's host command processor does with each
' command line.
'
' One fresh upstream TNC per case.  Each step is a line as the host sends it
' (objTCPIPCmd_OnDataIn upper-cases and trims it, then calls
' ProcessCommandFromHost, by reflection here), a protocol state to set
' first, or data queued as the data port would.  After every step the
' harness records what went on the wire (SendCommandToHost's Trim.ToUpper),
' any exception ProcessCommandFromHost let out (upstream's TCP read thread
' has no handler for it), the Main calls it made (codec, ID, two-tone,
' radio), the frames it sent, and the settings and state the commands read
' and write.
Imports System.IO
Imports System.Reflection

Module Host
    Private Const Flags As BindingFlags = BindingFlags.Instance Or BindingFlags.NonPublic Or BindingFlags.Public

    Private Class Runner
        Public Tnc As ARDOP_Win1.Main
        Public P As ARDOPprotocol
        Public Steps As New List(Of Object)
        Private wireSeen, callSeen, frameSeen As Integer

        Public Sub New()
            Tnc = Program.NewTnc(160)
            ' Main.InitializeFromIni's defaults (Program.ApplyDefaults leaves
            ' these unset): an empty INI.
            MCB.CaptureDevice = ""
            MCB.PlaybackDevice = ""
            MCB.DisplayFreq = 0
            MCB.BusyBlock = False
            MCB.AuxCalls = Nothing  ' not read from the INI: Nothing until MYAUX sets it
            MCB.CommandTrace = False
            MCB.DebugLog = True
            RCB = New RadioControlBlock()
            P = Tnc.objProtocol
            P.SetARDOPProtocolState(ProtocolState.DISC)
            P.ClearDataToSend()
            Tnc.objHI.Commands.Clear()
            Tnc.objHI.Wire.Clear()
            Tnc.HostCalls.Clear()
        End Sub

        Private Shared Function Str(s As String) As Object
            Return If(s Is Nothing, Nothing, CObj(s))
        End Function

        Private Sub Record(stepInfo As Dictionary(Of String, Object), exception As String)
            Dim wire As New List(Of Object)
            For i As Integer = wireSeen To Tnc.objHI.Wire.Count - 1
                wire.Add(Tnc.objHI.Wire(i))
            Next
            wireSeen = Tnc.objHI.Wire.Count
            Dim calls As New List(Of Object)
            For i As Integer = callSeen To Tnc.HostCalls.Count - 1
                calls.Add(Tnc.HostCalls(i))
            Next
            callSeen = Tnc.HostCalls.Count
            Dim frames As New List(Of Object)
            For i As Integer = frameSeen To Tnc.SentFrameNames.Count - 1
                frames.Add(Tnc.SentFrameNames(i))
            Next
            frameSeen = Tnc.SentFrameNames.Count
            Dim aux As Object = Nothing
            If MCB.AuxCalls IsNot Nothing Then
                Dim l As New List(Of Object)
                For Each a In MCB.AuxCalls
                    l.Add(Str(a))
                Next
                aux = l
            End If
            stepInfo("wire") = wire
            stepInfo("exception") = exception
            stepInfo("calls") = calls
            stepInfo("frames") = frames
            stepInfo("settings") = New Dictionary(Of String, Object) From {
                {"callsign", Str(MCB.Callsign)}, {"gridSquare", Str(MCB.GridSquare)},
                {"arqBandwidth", Str(MCB.ARQBandwidth)}, {"arqTimeout", MCB.ARQTimeout},
                {"arqConReqRepeats", MCB.ARQConReqRepeats}, {"autoBreak", MCB.AutoBreak},
                {"busyBlock", MCB.BusyBlock}, {"busyDet", MCB.BusyDet},
                {"captureDevice", Str(MCB.CaptureDevice)}, {"playbackDevice", Str(MCB.PlaybackDevice)},
                {"commandTrace", MCB.CommandTrace}, {"cwid", MCB.CWID}, {"debugLog", MCB.DebugLog},
                {"driveLevel", CInt(MCB.DriveLevel)}, {"enablePingAck", MCB.EnablePingAck},
                {"fecId", MCB.FECId}, {"fecMode", Str(MCB.FECMode)}, {"fecRepeats", CInt(MCB.FECRepeats)},
                {"leaderLength", CInt(MCB.LeaderLength)}, {"trailerLength", CInt(MCB.TrailerLength)},
                {"protocolMode", Str(MCB.ProtocolMode)}, {"slowCpu", MCB.SlowCPU}, {"squelch", MCB.Squelch},
                {"tuningRange", CInt(MCB.TuningRange)}, {"auxCalls", aux}, {"displayFreq", MCB.DisplayFreq.ToString("R", Globalization.CultureInfo.InvariantCulture)},
                {"radioControl", RCB.RadioControl}, {"radioPttPort", Str(RCB.PTTPort)}}
            stepInfo("state") = P.GetARDOPProtocolState.ToString.ToUpper
            stepInfo("listen") = P.Listen
            stepInfo("monitor") = P.Monitor
            stepInfo("queued") = P.DataToSend
            stepInfo("arqDisconnect") = P.blnARQDisconnect
            stepInfo("codecStarted") = Tnc.blnCodecStarted
            stepInfo("closing") = Tnc.blnClosing
            Steps.Add(stepInfo)
        End Sub

        ' A command line as the host sends it (without the CR).
        Public Sub Cmd(line As String)
            Dim exception As String = Nothing
            Try
                Tnc.objHI.GetType().GetMethod("ProcessCommandFromHost", Flags).Invoke(Tnc.objHI, New Object() {line.ToUpper.Trim})
            Catch ex As TargetInvocationException
                exception = ex.InnerException.GetType().Name
            End Try
            Record(New Dictionary(Of String, Object) From {{"op", "cmd"}, {"line", line}}, exception)
        End Sub

        Public Sub SetState(state As String)
            P.SetARDOPProtocolState(CType([Enum].Parse(GetType(ProtocolState), state), ProtocolState))
            Record(New Dictionary(Of String, Object) From {{"op", "state"}, {"state", state}}, Nothing)
        End Sub

        ' Data from the data port: objTCPIPData_OnDataIn -> AddDataToDataToSend.
        Public Sub Queue(length As Integer)
            Dim b(length - 1) As Byte
            For i As Integer = 0 To length - 1
                b(i) = CByte((7 * i + 1) Mod 256)
            Next
            P.AddDataToDataToSend(b)
            Record(New Dictionary(Of String, Object) From {{"op", "queue"}, {"length", length}}, Nothing)
        End Sub

        Public Function Finish(name As String) As Dictionary(Of String, Object)
            For Each t In {"tmrSendTimeout", "tmrIRSPendingTimeout", "tmrFinalID", "tmrPollOBQueue"}
                CType(P.GetType().GetProperty(t, Flags).GetValue(P, Nothing), Timers.Timer).Stop()
            Next
            Return New Dictionary(Of String, Object) From {{"name", name}, {"steps", Steps}}
        End Function
    End Class

    ' Each case: a name and its steps.  "> LINE" is a command line, "= STATE"
    ' sets the protocol state, "+ N" queues N bytes of data.
    Private Function Cases() As List(Of KeyValuePair(Of String, String()))
        Dim c As New List(Of KeyValuePair(Of String, String()))
        Dim add = Sub(name As String, steps As String()) c.Add(New KeyValuePair(Of String, String())(name, steps))
        Dim bool = Function(cmd As String) New String() {"> " & cmd, "> " & cmd & " TRUE", "> " & cmd, "> " & cmd & " false",
                                                         "> " & cmd, "> " & cmd & " YES", "> " & cmd & " 1", "> " & cmd}
        add("abort", {"> ABORT", "= ISS", "> abort"})
        add("arqbw", {"> ARQBW", "> ARQBW 2000MAX", "> ARQBW", "> arqbw 200forced", "> ARQBW 300MAX",
                      "> ARQBW 500", "> ARQBW  1000FORCED", "> ARQBW 500MAX 1", "> ARQBW"})
        add("arqcall", {"> ARQCALL K1ABC 5", "> PROTOCOLMODE ARQ", "> ARQCALL K1ABC", "> ARQCALL K1ABC 1",
                        "> ARQCALL K1ABC 16", "> ARQCALL K1ABC X", "> ARQCALL 12345 5", "> ARQCALL K1ABC 2.5",
                        "> arqcall k1abc-7 3"})
        add("arqcall-cq", {"> PROTOCOLMODE ARQ", "> ARQCALL CQ 4"})
        add("arqtimeout", {"> ARQTIMEOUT", "> ARQTIMEOUT 29", "> ARQTIMEOUT 30", "> ARQTIMEOUT 600",
                           "> ARQTIMEOUT 601", "> ARQTIMEOUT X", "> ARQTIMEOUT 45.5", "> ARQTIMEOUT"})
        add("autobreak", bool("AUTOBREAK"))
        add("break", {"> BREAK", "= IRS", "> break"})
        add("buffer", {"> BUFFER", "+ 100", "> BUFFER", "> BUFFER 5", "> PURGEBUFFER", "> BUFFER",
                       "> RESTOREBUFFER", "> BUFFER"})
        add("busyblock", bool("BUSYBLOCK"))
        add("busydet", {"> BUSYDET", "> BUSYDET 0", "> BUSYDET 10", "> BUSYDET 11", "> BUSYDET -1",
                        "> BUSYDET X", "> BUSYDET 7.6", "> BUSYDET"})
        add("capture", {"> CAPTURE", "> CAPTURE Line In (Realtek Audio)", "> CAPTURE", "> CAPTUREDEVICES",
                        "> CAPTUREDEVICES X"})
        add("close", {"> CLOSE"})
        add("cmdtrace", bool("CMDTRACE"))
        add("codec", {"> CODEC", "> CODEC FALSE", "> CODEC", "> CODEC TRUE", "> CODEC X", "> CODEC"})
        add("cwid", bool("CWID"))
        add("datatosend", {"> DATATOSEND", "+ 50", "> DATATOSEND", "> DATATOSEND 5", "> DATATOSEND 0",
                           "> DATATOSEND", "> DATATOSEND X"})
        add("debuglog", bool("DEBUGLOG"))
        add("disconnect", {"> DISCONNECT", "= IRS", "> DISCONNECT", "= IDLE", "> disconnect",
                           "= ISS", "> DISCONNECT", "= IRStoISS", "> DISCONNECT", "= FECSend", "> DISCONNECT",
                           "= OFFLINE", "> DISCONNECT"})
        add("display", {"> DISPLAY", "> DISPLAY 14100", "> DISPLAY", "> DISPLAY 14100000", "> DISPLAY 7.1",
                        "> DISPLAY X"})
        add("drivelevel", {"> DRIVELEVEL", "> DRIVELEVEL 0", "> DRIVELEVEL 100", "> DRIVELEVEL 101",
                           "> DRIVELEVEL -1", "> DRIVELEVEL X", "> DRIVELEVEL 55.5", "> DRIVELEVEL"})
        add("enablepingack", bool("ENABLEPINGACK"))
        add("fault", {"> FAULT something went wrong", "> FAULT"})
        add("fecid", bool("FECID"))
        add("fecmode", {"> FECMODE", "> FECMODE 4FSK.200.50S", "> FECMODE", "> fecmode 16qam.2000.100",
                        "> FECMODE 4FSK.2000.600", "> FECMODE BOGUS", "> FECMODE 4PSK.500", "> FECMODE"})
        add("fecrepeats", {"> FECREPEATS", "> FECREPEATS 0", "> FECREPEATS 5", "> FECREPEATS 6",
                           "> FECREPEATS X", "> FECREPEATS -1", "> FECREPEATS"})
        add("fecsend", {"> FECSEND", "> FECSEND X", "+ 40", "> FECSEND TRUE", "> FECSEND FALSE"})
        add("gridsquare", {"> GRIDSQUARE", "> GRIDSQUARE FN31", "> GRIDSQUARE", "> GRIDSQUARE fn31pr",
                           "> GRIDSQUARE FN31PR12", "> GRIDSQUARE FN3", "> GRIDSQUARE ZZ99", "> GRIDSQUARE FN31PZ",
                           "> GRIDSQUARE FN31PR1A", "> GRIDSQUARE"})
        add("initialize", {"> INITIALIZE"})
        add("leader", {"> LEADER", "> LEADER 119", "> LEADER 120", "> LEADER 130", "> LEADER 150",
                       "> LEADER 2500", "> LEADER 2501", "> LEADER X", "> LEADER 249.9", "> LEADER"})
        add("listen", bool("LISTEN"))
        add("monitor", bool("MONITOR"))
        add("myaux", {"> MYAUX", "> MYAUX W1AW,K1ABC-7", "> MYAUX", "> MYAUX N0CALL, BAD!", "> MYAUX",
                      "> MYAUX A1,B2,C3,D4,E5,F6,G7,H8,I9,J10,K11"})
        add("mycall", {"> MYCALL", "> MYCALL K1ABC-7", "> MYCALL", "> mycall w1aw", "> MYCALL BAD!",
                       "> MYCALL 12345", "> MYCALL K1ABC-16", "> MYCALL"})
        add("ping", {"> PING K1ABC 3", "> PING K1ABC 0", "> PING K1ABC 16", "> PING K1ABC", "> PING BAD! 2",
                     "> PING K1ABC X", "= ISS", "> PING K1ABC 2"})
        add("ping-15", {"> PING K1ABC 15"})
        add("playback", {"> PLAYBACK", "> PLAYBACK Speakers (USB Audio CODEC)", "> PLAYBACK",
                         "> PLAYBACKDEVICES", "> PLAYBACKDEVICES X"})
        add("protocolmode", {"> PROTOCOLMODE", "= ISS", "> PROTOCOLMODE ARQ", "> PROTOCOLMODE",
                             "> PROTOCOLMODE fec", "> PROTOCOLMODE X", "> PROTOCOLMODE"})
        add("radio", {"> RADIOANT", "> RADIOANT 2", "> RADIOANT 3", "> RADIOCTRL", "> RADIOCTRLBAUD",
                      "> RADIOCTRLBAUD 9600", "> RADIOCTRLBAUD 300", "> RADIOCTRLPORT", "> RADIOFILTERBW",
                      "> RADIOFILTERBW 500", "> RADIOFILTERBW 700", "> RADIOFILTERBW X", "> RADIOFREQ",
                      "> RADIOFREQ 14100000", "> RADIOFREQ X", "> RADIOICOMADD", "> RADIOICOMADD 7C",
                      "> RADIOICOMADD 7G", "> RADIOISC", "> RADIOISC TRUE", "> RADIOMENU", "> RADIOMENU FALSE",
                      "> RADIOMODE", "> RADIOMODE USBD", "> RADIOMODE LSB", "> RADIOMODEL", "> RADIOMODELS",
                      "> RADIOPTT", "> RADIOPTTDTR", "> RADIOPTTRTS", "> RADIOCTRLDTR", "> RADIOCTRLRTS"})
        add("radio-noradio", {"> RADIOCTRLDTR TRUE"})
        add("radio-ctrl", {"> RADIOCTRL TRUE", "> RADIOCTRLDTR TRUE", "> RADIOCTRLRTS FALSE",
                           "> RADIOCTRLPORT COM3", "> RADIOFILTERBW 2000", "> RADIOFREQ 7100000",
                           "> RADIOMODEL Icom 7300", "> RADIOMODEL", "> RADIOMODEL Nonesuch", "> RADIOMODELS",
                           "> RADIOPTT CATPTT", "> RADIOPTT VOX/SIGNALINK", "> RADIOPTT com4", "> RADIOPTT X",
                           "> RADIOPTTDTR TRUE", "> RADIOPTTRTS TRUE", "> RADIOPTTRTS", "> RADIOCTRL FALSE",
                           "> RADIOCTRL"})
        add("sendid", {"> SENDID", "= IRS", "> SENDID"})
        add("setupmenu", {"> SETUPMENU", "> SETUPMENU FALSE", "> SETUPMENU", "> SETUPMENU X"})
        add("slowcpu", bool("SLOWCPU"))
        add("squelch", {"> SQUELCH", "> SQUELCH 0", "> SQUELCH 1", "> SQUELCH 10", "> SQUELCH 11",
                        "> SQUELCH X", "> SQUELCH"})
        add("state", {"> STATE", "= IRS", "> STATE", "= IRStoISS", "> STATE", "= FECRcv", "> STATE",
                      "> STATE X"})
        add("trailer", {"> TRAILER", "> TRAILER 0", "> TRAILER 30", "> TRAILER 50", "> TRAILER 200",
                        "> TRAILER 201", "> TRAILER -1", "> TRAILER X", "> TRAILER"})
        add("tunerange", {"> TUNERANGE", "> TUNERANGE 0", "> TUNERANGE 50", "> TUNERANGE 75",
                          "> TUNERANGE 200", "> TUNERANGE  150 ", "> TUNERANGE X", "> TUNERANGE"})
        add("twotonetest", {"> TWOTONETEST", "= ISS", "> TWOTONETEST"})
        add("version", {"> VERSION", "> VERSION X"})
        add("syntax", {"> FOO", "> ", ">    ", "> mycall", ">   MyCall   K1ABC  ", "> MYCALL",
                       "> GRIDSQUARE   FN31   ", "> GRIDSQUARE", "> STATE?"})
        Return c
    End Function

    Function HostScript(outPath As String) As Integer
        Dim results As New List(Of Object)
        For Each kv In Cases()
            Dim r As New Runner()
            For Each stepText In kv.Value
                Dim op = stepText.Substring(0, 1)
                Dim arg = stepText.Substring(2)
                Select Case op
                    Case ">" : r.Cmd(arg)
                    Case "=" : r.SetState(arg)
                    Case "+" : r.Queue(Integer.Parse(arg))
                    Case Else : Throw New ArgumentException("bad step " & stepText)
                End Select
            Next
            results.Add(r.Finish(kv.Key))
        Next
        Dim doc As New Dictionary(Of String, Object) From {
            {"source", "ARDOP_Win 1.0.2.9 ProcessCommandFromHost (unmodified, extracted) via ardopwin-harness host-script on " &
                       Program.RuntimeDescription()},
            {"upstreamCommit", Program.UpstreamCommit()},
            {"cases", results}}
        File.WriteAllText(outPath, Json.Serialize(doc))
        Console.WriteLine("wrote " & results.Count & " host cases to " & outPath)
        Return 0
    End Function
End Module
