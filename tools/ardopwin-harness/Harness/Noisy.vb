' generate-noisy: clean frames with ARDOP_Win's own pink noise
' (Channel.AddPinkNoiseToFloat, as the Test form's AddNoise applies it),
' around each mode's decode threshold, with the result from ARDOP_Win's
' receiver as the expectation.
'
' Each frame is decoded at every whole S:N from +25 to -20 dB.  ARDOP_Win's
' receiver is not monotonic in S:N (an isolated step can fail well above
' the threshold, e.g. a leader that is never detected), so the threshold
' ("pass") is the bottom of the lowest run of five steps that all decode,
' and the step below it is "fail".  Vectors are written for pass, fail,
' 6 dB above pass ("margin") and every failing step above pass
' ("anomaly").  A frame with no such run (4FSK.2000.600S) gets a sweep from
' +25 to 0 dB in 5 dB steps ("sweep") instead.  VB's Rnd is reseeded with Rnd(-seed) before each noise run,
' and the seed depends only on the frame and the S:N, so the output is
' deterministic and ardop::channel::addUpstreamNoise reproduces it.

Imports System.IO
Imports System.Text

Module Noisy
    Private Const ScanTopDb As Integer = 25
    Private Const ScanBottomDb As Integer = -20
    Private Const StableRun As Integer = 5

    ' Frames with noise vectors: every even data frame plus a few
    ' control/special frames.
    Private ReadOnly ControlNames As String() = {"BREAK", "DataACK_Q80", "ConReq500M", "IDFrame"}

    ' Test.vb AddNoise, after reseeding Rnd.  Int32 = Double rounds to even.
    Friend Function AddNoise(samples As Int32(), snDb As Integer, seed As Integer) As Int32()
        Rnd(-CSng(seed))
        Dim channel As New Channel()
        Dim dblInputSamples(samples.Length - 1) As Double
        For i As Integer = 0 To samples.Length - 1
            dblInputSamples(i) = samples(i)
        Next
        Dim dblSamplesWithNoise = channel.AddPinkNoiseToFloat(dblInputSamples, snDb, 0)
        Dim intSamplesWithNoise(dblSamplesWithNoise.Length - 1) As Int32
        For i As Integer = 0 To dblSamplesWithNoise.Length - 1
            intSamplesWithNoise(i) = dblSamplesWithNoise(i)
        Next
        Return intSamplesWithNoise
    End Function

    Private Function Seed(caseIndex As Integer, snDb As Integer) As Integer
        Return 1000 * (caseIndex + 1) + (snDb + 100)
    End Function

    ' Accepted with the clean frame's status text (frame name, callsigns, Q)
    ' and, for data frames, the right payload.
    Private Function Decodes(c As Program.FrameCase, cleanStatus As String, decoded As Program.DecodeResult) As Boolean
        If Not decoded.DecodeOK OrElse decoded.StatusText <> cleanStatus Then Return False
        If c.Payload IsNot Nothing Then
            Return decoded.HostData.Contains(Program.Hex(Encoding.ASCII.GetBytes("FEC").Concat(c.Payload).ToArray()))
        End If
        Return True
    End Function

    Friend Function GenerateNoisy(outDir As String, leaderMs As Integer) As Integer
        Directory.CreateDirectory(outDir)
        Dim commit = Program.UpstreamCommit()
        Dim tnc = Program.NewTnc(leaderMs)
        Dim selected = Program.BuildCases(tnc, leaderMs).Where(
            Function(c) (c.Kind = "data" AndAlso (c.FrameType And 1) = 0) OrElse ControlNames.Contains(c.Name)).ToList()
        Dim thresholds As New List(Of Object)
        Dim written As Integer = 0

        For index As Integer = 0 To selected.Count - 1
            Dim c = selected(index)
            Dim cleanFile = c.Name.Replace(".", "_")
            Dim cleanStatus = Program.DecodeSamples(c.Samples, leaderMs).StatusText
            Dim scan As New Dictionary(Of Integer, Boolean)
            For sn As Integer = ScanTopDb To ScanBottomDb Step -1
                scan(sn) = Decodes(c, cleanStatus, Program.DecodeSamples(AddNoise(c.Samples, sn, Seed(index, sn)), leaderMs))
            Next
            Dim passDb As Integer? = Nothing
            For sn As Integer = ScanBottomDb To ScanTopDb - StableRun + 1
                Dim low = sn
                If Enumerable.Range(low, StableRun).All(Function(x) scan(x)) Then passDb = sn : Exit For
            Next
            Dim decodesAt = Enumerable.Range(ScanBottomDb, ScanTopDb - ScanBottomDb + 1).Where(Function(x) scan(x)).ToList()
            Dim levelOf As New Dictionary(Of Integer, String)
            Dim failDb As Integer? = Nothing
            Dim anomalies As New List(Of Integer)
            If passDb.HasValue Then
                ' The step below pass fails, or it would start a lower run.
                If passDb.Value > ScanBottomDb Then failDb = passDb.Value - 1
                anomalies = Enumerable.Range(passDb.Value + 1, ScanTopDb - passDb.Value).Where(Function(x) Not scan(x)).ToList()
                levelOf(passDb.Value) = "pass"
                If failDb.HasValue Then levelOf(failDb.Value) = "fail"
                Dim margin = Math.Min(ScanTopDb, passDb.Value + 6)
                If Not levelOf.ContainsKey(margin) Then levelOf(margin) = "margin"
                For Each a In anomalies
                    If Not levelOf.ContainsKey(a) Then levelOf(a) = "anomaly"
                Next
                Console.WriteLine($"{c.Name,-18} pass {passDb.Value,3} dB" & If(failDb.HasValue, $", fail {failDb.Value,3} dB", "") &
                                  If(anomalies.Count > 0, ", also fails at " & String.Join(" ", anomalies.Select(Function(x) x.ToString()).ToArray()), ""))
            Else
                ' No stable threshold: a coarse sweep instead.
                For sn As Integer = ScanTopDb To 0 Step -5
                    levelOf(sn) = "sweep"
                Next
                Console.WriteLine($"{c.Name,-18} no {StableRun}-step run; decodes at " & String.Join(" ", decodesAt.Select(Function(x) x.ToString()).ToArray()))
            End If
            thresholds.Add(New Dictionary(Of String, Object) From {
                {"frameName", c.Name}, {"frameType", CInt(c.FrameType)},
                {"passDb", If(passDb.HasValue, CObj(passDb.Value), Nothing)},
                {"failDb", If(failDb.HasValue, CObj(failDb.Value), Nothing)},
                {"failingStepsAbovePass", anomalies},
                {"decodesAtDb", decodesAt}})

            Dim levels = levelOf.OrderByDescending(Function(kv) kv.Key).Select(Function(kv) New KeyValuePair(Of String, Integer)(kv.Value, kv.Key)).ToList()

            For Each level In levels
                Dim sn = level.Value
                Dim rndSeed = Seed(index, sn)
                Dim samples = AddNoise(c.Samples, sn, rndSeed)
                Dim decoded = Program.DecodeSamples(samples, leaderMs)
                Dim fileBase = $"{cleanFile}_SN{If(sn < 0, "m", "p")}{Math.Abs(sn)}"
                Program.WriteWav(Path.Combine(outDir, fileBase & ".wav"), samples)
                Dim sidecar As New Dictionary(Of String, Object) From {
                    {"formatVersion", 1},
                    {"frameName", c.Name},
                    {"frameType", CInt(c.FrameType)},
                    {"kind", "noisy"},
                    {"cleanVector", "ardop_win/" & cleanFile},
                    {"sessionIdentifier", CInt(Program.UnconnectedSessionID)},
                    {"payloadHex", If(c.Payload Is Nothing, "", Program.Hex(c.Payload))},
                    {"payloadLength", If(c.Payload Is Nothing, 0, c.Payload.Length)},
                    {"encodedHex", Program.Hex(c.Encoded)},
                    {"sampleRate", Program.SampleRate},
                    {"sampleCount", samples.Length},
                    {"samplesSha256", Program.SamplesHash(samples)},
                    {"leaderMs", leaderMs},
                    {"channel", New Dictionary(Of String, Object) From {
                        {"model", "ARDOP_Win Channel.AddPinkNoiseToFloat (Test form AddNoise)"},
                        {"snDb", sn},
                        {"rndSeed", rndSeed},
                        {"noiseLeaderSamples", 4096},
                        {"level", level.Key},
                        {"thresholdPassDb", If(passDb.HasValue, CObj(passDb.Value), Nothing)},
                        {"thresholdFailDb", If(failDb.HasValue, CObj(failDb.Value), Nothing)}}},
                    {"parameters", c.Parameters},
                    {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness generate-noisy on " & Program.RuntimeDescription()},
                    {"upstreamCommit", commit},
                    {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
                    {"expected", New Dictionary(Of String, Object) From {
                        {"decodeOK", Decodes(c, cleanStatus, decoded)},
                        {"frames", decoded.Frames},
                        {"statusText", decoded.StatusText},
                        {"quality", decoded.Quality},
                        {"lastRcvdFrameQuality", decoded.LastRcvdFrameQuality},
                        {"hostData", decoded.HostData}}},
                    {"notes", "The clean ardop_win frame with upstream's pink noise: Rnd(-rndSeed), then AddPinkNoiseToFloat(samples, snDb, 0) (S:N is power in 0-3 kHz relative to the whole frame's RMS; 4096 samples of noise alone come first), then CInt to Int32. Decoders should add silence before and after. Expected values come from ARDOP_Win's own receiver (ProcessNewSamples, DISC, FEC mode); expected.decodeOK means the frame was accepted with the clean frame's status text and, for data frames, the right payload."}}
                File.WriteAllText(Path.Combine(outDir, fileBase & ".json"), Json.Serialize(sidecar, indent:=True) & vbLf)
                written += 1
            Next
        Next
        File.WriteAllText(Path.Combine(outDir, "thresholds.json"), Json.Serialize(New Dictionary(Of String, Object) From {
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness generate-noisy on " & Program.RuntimeDescription()},
            {"upstreamCommit", commit},
            {"notes", "ARDOP_Win decoding each frame at every whole S:N from +25 to -20 dB (pink noise 0-3 kHz, Channel.vb), one fixed noise seed per step. passDb is the bottom of the lowest run of 5 steps that all decode; failDb is the step below it; failingStepsAbovePass lists isolated failures above passDb; decodesAtDb lists every step that decoded. passDb is null when no 5-step run exists. One noise realisation per step, so this is a regression reference, not a threshold measurement."},
            {"frames", thresholds}}, indent:=True) & vbLf)
        Console.WriteLine($"{selected.Count} frames, {written} noisy vectors")
        Return 0
    End Function
End Module
