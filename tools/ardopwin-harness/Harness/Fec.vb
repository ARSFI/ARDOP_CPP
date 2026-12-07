' fec-table: what ARDOP_Win's FEC sender transmits, frame by frame, so a
' port can be checked against it.
'
' Drives the unmodified ARDOPprotocol.StartFEC and GetNextFrame (which
' calls GetNextFECFrame) the way Main.MainPoll does: StartFEC queues the
' first frame; each time playback would end, GetNextFrame decides whether to
' play again (True) and may first replace the frame with SendFrame.  So the
' frames on the air are the first SendFrame, then the latest frame once per
' True.  The shim's SoundIsPlaying is always False, so StartFEC never waits.
'
' Recorded per case: StartFEC's return value, each play (the frame's display
' name and the SHA-256 of its samples as Int32 little-endian), whether a
' GetNextFrame threw (upstream's MainPoll catches and logs it), every host
' command, and the protocol state at the end.
Imports System.IO
Imports System.Security.Cryptography

Module Fec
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

    ' Deterministic payload: byte i of session s is (37 * i + 11 * s + 5) Mod 256.
    Private Function Payload(session As Integer, length As Integer) As Byte()
        Dim b(length - 1) As Byte
        For i As Integer = 0 To length - 1
            b(i) = CByte((37 * i + 11 * session + 5) Mod 256)
        Next
        Return b
    End Function

    Private Function Capacity(mode As String) As Integer
        Dim info As New FrameInfo()
        Dim odd As Boolean, numCar, baud, dataLen, rsLen As Integer, modName As String = "", typeName As String = ""
        info.FrameInfo(info.FrameCode(mode & ".E"), odd, numCar, modName, baud, dataLen, rsLen, typeName)
        Return dataLen * numCar
    End Function

    Private Function RunCase(mode As String, repeats As Integer, sendId As Boolean, sizes As Integer(),
                             abortAfterPlays As Integer) As Dictionary(Of String, Object)
        Dim tnc = Program.NewTnc(160)
        MCB.FECMode = mode
        MCB.FECRepeats = CShort(repeats)
        MCB.FECId = sendId
        tnc.objProtocol.SetARDOPProtocolState(ProtocolState.DISC)
        ' bytDataToSend is a global (Globals.vb), so a case that stops with
        ' data queued would leave it to the next TNC: empty it first.
        tnc.objProtocol.ClearDataToSend()
        tnc.objHI.Commands.Clear()

        Dim plays As New List(Of Object), starts As New List(Of Boolean)
        Dim threw = False
        For s As Integer = 0 To sizes.Length - 1
            Dim sentBefore = tnc.SentFrames.Count
            Dim started = tnc.objProtocol.StartFEC(Payload(s, sizes(s)), mode, repeats, sendId)
            starts.Add(started)
            If tnc.SentFrames.Count = sentBefore Then Continue For
            plays.Add(New Dictionary(Of String, Object) From {
                {"name", tnc.SentFrameNames(tnc.SentFrameNames.Count - 1)}, {"sha", Sha(tnc.SentFrames(tnc.SentFrames.Count - 1))}})
            For guard As Integer = 0 To 400
                If plays.Count = abortAfterPlays Then tnc.objProtocol.Abort()
                Dim more As Boolean
                Try
                    more = tnc.objProtocol.GetNextFrame()
                Catch ex As Exception
                    threw = True
                    Exit For
                End Try
                If Not more Then Exit For
                plays.Add(New Dictionary(Of String, Object) From {
                    {"name", tnc.SentFrameNames(tnc.SentFrameNames.Count - 1)}, {"sha", Sha(tnc.SentFrames(tnc.SentFrames.Count - 1))}})
            Next
            If threw Then Exit For
        Next
        Return New Dictionary(Of String, Object) From {
            {"mode", mode}, {"repeats", repeats}, {"sendId", sendId}, {"sizes", sizes.ToList()},
            {"abortAfterPlays", abortAfterPlays}, {"startFec", starts}, {"plays", plays}, {"threw", threw},
            {"commands", tnc.objHI.Commands.ToList()},
            {"finalState", tnc.objProtocol.GetARDOPProtocolState.ToString.ToUpper}}
    End Function

    Friend Function Write(outFile As String) As Integer
        Dim modes = {"4FSK.200.50S", "4PSK.200.100", "16QAM.500.100", "8PSK.1000.100", "4PSK.2000.100", "4FSK.2000.600S"}
        Dim cases As New List(Of Object)
        For Each mode In modes
            Dim cap = Capacity(mode)
            For Each repeats In {0, 2}
                For Each sendId In {False, True}
                    cases.Add(RunCase(mode, repeats, sendId, {2 * cap + 3}, -1))
                Next
            Next
            cases.Add(RunCase(mode, 0, False, {cap}, -1))                 ' exactly one frame
            cases.Add(RunCase(mode, 1, False, {cap, 5}, -1))              ' a second session continues the parity
            cases.Add(RunCase(mode, 2, False, {3 * cap}, 2))              ' FECSEND FALSE after two plays
            cases.Add(RunCase(mode, 1, True, {0, 4}, -1))                 ' no data: refused, then a real session
        Next
        File.WriteAllText(outFile, Json.Serialize(New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness fec-table on " & Program.RuntimeDescription()},
            {"upstreamCommit", Program.UpstreamCommit()},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
            {"notes", "StartFEC then GetNextFrame until it returns False, as MainPoll after each playback. MCB as InitializeFromIni with Callsign W1AW, GridSquare FN31pr, LeaderLength 160, TrailerLength 0, ProtocolMode FEC; a fresh TNC in DISC per case; consecutive sizes are consecutive StartFEC calls on that TNC. Payload byte i of session s = (37 i + 11 s + 5) mod 256. abortAfterPlays = Abort() (FECSEND FALSE) once that many frames have played (-1: never). plays = frames on the air: name = strCurrentFrameFilename, sha = SHA-256 of the samples (Int32 LE). threw = a GetNextFrame raised an exception (MainPoll logs it; nothing more is sent). The shim's KeyPTT sends no PTT commands."},
            {"cases", cases}}, indent:=False) & vbLf)
        Console.WriteLine($"{cases.Count} FEC cases")
        Return 0
    End Function
End Module
