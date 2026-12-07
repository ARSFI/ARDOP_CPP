' busy-table: ARDOP_Win's busy detector, block by block, so a port can be
' checked against it.
'
' Replays the DSP half of Main.UpdateBusyDetector (a 1024-point FFT of each
' 1024-sample capture block, bins 25-231 as power, tune lines from
' ExtractARQBandwidth and MCB.TuningRange) and calls the unmodified
' BusyDetector.BusyDetect3 on a fresh detector per case.  The DISC-only
' BUSY TRUE/FALSE host messages are protocol, not recorded here.
'
' BusyDetect3 times its 5 s hold with Date.UtcNow.  To make that
' deterministic, before each block the detector's private timestamps are
' moved back by one block period (1024/12000 s, accumulated in exact ticks),
' so the detector sees capture time instead of wall time.  Only differences
' from UtcNow matter, and the hold (58.6 blocks) is far from a block
' boundary, so the run's own microseconds cannot change a decision.
'
' Input per case: the clean ardop_win frame with 1 s of zeros before and 7 s
' after, then upstream's pink noise over the whole (Noisy.AddNoise: Rnd(-seed),
' AddPinkNoiseToFloat, CInt), clamped to Int16 as the capture path does.
' A port regenerates it with ardop::channel::addUpstreamNoise.
Imports System.IO
Imports System.Reflection

Module Busy
    Private Const BlockSize As Integer = 1024
    Private Const PadBeforeMs As Integer = 1000
    Private Const PadAfterMs As Integer = 7000

    Private Function Bits(d As Double) As String
        Return BitConverter.DoubleToInt64Bits(d).ToString("X16")
    End Function

    ' Capture time of block k, in 100 ns ticks, rounded.
    Private Function BlockTicks(k As Integer) As Long
        Return CLng(Math.Round(k * CDbl(BlockSize) * 10000000.0 / Program.SampleRate, MidpointRounding.AwayFromZero))
    End Function

    Private Sub ShiftDates(det As BusyDetector, ticks As Long)
        For Each f In GetType(BusyDetector).GetFields(BindingFlags.Instance Or BindingFlags.NonPublic)
            If Not f.Name.StartsWith("dtt") Then Continue For
            Dim v = f.GetValue(det)
            If TypeOf v Is Date Then f.SetValue(det, DirectCast(v, Date).AddTicks(-ticks))
        Next
    End Sub

    Private Function Field(det As BusyDetector, contains As String) As Object
        For Each f In GetType(BusyDetector).GetFields(BindingFlags.Instance Or BindingFlags.NonPublic Or BindingFlags.Static)
            If f.Name.Contains(contains) Then Return f.GetValue(If(f.IsStatic, Nothing, det))
        Next
        Throw New MissingFieldException("BusyDetector", contains)
    End Function

    Private Function StaticValue(det As BusyDetector, name As String) As Double
        ' VB Static locals compile to fields named "$STATIC$BusyDetect3$...$<name>".
        Return CDbl(Field(det, "$" & name))
    End Function

    Friend Function RunCase(tnc As ARDOP_Win1.Main, samples As Int32(), bandwidths As String(), switchBlock As Integer,
                            busyDet As Integer) As Dictionary(Of String, Object)
        MCB.TuningRange = 100
        MCB.BusyDet = busyDet
        MCB.ARQBandwidth = bandwidths(0)
        Dim det As New BusyDetector(tnc)
        Dim fft As New FFT
        Dim dblI(BlockSize - 1) As Double, dblQ(BlockSize - 1) As Double
        Dim dblReF(BlockSize - 1) As Double, dblImF(BlockSize - 1) As Double
        Dim dblMag(206) As Double
        Dim raw As New Text.StringBuilder, result As New Text.StringBuilder
        Dim narrow As New List(Of String), wide As New List(Of String), lows As New List(Of Integer)
        Dim blocks = samples.Length \ BlockSize
        For k As Integer = 0 To blocks - 1
            If k = switchBlock AndAlso bandwidths.Length > 1 Then MCB.ARQBandwidth = bandwidths(1)
            If k > 0 Then ShiftDates(det, BlockTicks(k) - BlockTicks(k - 1))
            For i As Integer = 0 To BlockSize - 1
                dblI(i) = CDbl(CShort(Math.Max(-32768, Math.Min(32767, samples(k * BlockSize + i)))))
            Next
            ' As UpdateBusyDetector.
            fft.FourierTransform(BlockSize, dblI, dblQ, dblReF, dblImF, False)
            For i As Integer = 0 To dblMag.Length - 1
                dblMag(i) = (dblReF(i + 25) ^ 2 + dblImF(i + 25) ^ 2)
            Next i
            Dim intDelta = CInt((ExtractARQBandwidth() \ 2 + MCB.TuningRange) / 11.719)
            Dim intTuneLineLow = Math.Max((103 - intDelta), 3)
            Dim intTuneLineHi = Math.Min((103 + intDelta), 203)
            Dim busy = det.BusyDetect3(dblMag, intTuneLineLow, intTuneLineHi)
            raw.Append(If(CBool(Field(det, "blnBusy")), "1"c, "0"c))
            result.Append(If(busy, "1"c, "0"c))
            narrow.Add(Bits(StaticValue(det, "dblAvgStoNNarrow")))
            wide.Add(Bits(StaticValue(det, "dblAvgStoNWide")))
            lows.Add(intTuneLineLow)
        Next
        Return New Dictionary(Of String, Object) From {
            {"blocks", blocks}, {"tuneLineLow", lows.Distinct().ToList()},
            {"raw", raw.ToString()}, {"busy", result.ToString()},
            {"avgNarrowBits", narrow}, {"avgWideBits", wide}}
    End Function

    Friend Function Write(vectorDir As String, outFile As String) As Integer
        Dim tnc = Program.NewTnc(240)
        Dim frames = {"4FSK_200_50S_E", "8PSK_500_100_E", "16QAM_2000_100_E", "ConReq500M"}
        Dim cases As New List(Of Object)
        Dim index = 0
        For Each frame In frames
            Dim clean = Program.ReadWav(Path.Combine(Path.Combine(vectorDir, "ardop_win"), frame & ".wav"))
            Dim padded As New List(Of Int32)
            padded.AddRange(New Int32(Program.SampleRate * PadBeforeMs \ 1000 - 1) {})
            padded.AddRange(clean)
            padded.AddRange(New Int32(Program.SampleRate * PadAfterMs \ 1000 - 1) {})
            For Each snDb In {10, 0, -8}
                Dim seed = 7000 + index
                Dim input = Noisy.AddNoise(padded.ToArray(), snDb, seed)
                For Each bw In {"500MAX", "2000MAX", "200FORCED>1000MAX"}
                    For Each busyDet In {5, 10}
                        Dim bws = bw.Split(">"c)
                        Dim c = RunCase(tnc, input, bws, 40, busyDet)
                        c("frame") = frame : c("snDb") = snDb : c("rndSeed") = seed
                        c("arqBandwidth") = bws : c("switchBlock") = If(bws.Length > 1, 40, -1) : c("busyDet") = busyDet
                        cases.Add(c)
                    Next
                Next
                index += 1
            Next
        Next
        File.WriteAllText(outFile, Json.Serialize(New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness busy-table on " & Program.RuntimeDescription()},
            {"upstreamCommit", Program.UpstreamCommit()},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
            {"notes", "Main.UpdateBusyDetector's DSP and BusyDetector.BusyDetect3 per 1024-sample block. Input: ardop_win/<frame>.wav with " & PadBeforeMs & " ms of zeros before and " & PadAfterMs & " ms after, then Noisy.AddNoise(snDb, rndSeed) over the whole, clamped to Int16; trailing samples short of a block are not processed. TuningRange 100. arqBandwidth changes from [0] to [1] at switchBlock. Detector time = capture time (block * 1024 / 12000 s). raw = BusyDetect3's blnBusy, busy = its return value (blnLastBusy), avg*Bits = its Static dblAvgStoNNarrow/Wide after the block, IEEE-754."},
            {"cases", cases}}, indent:=False) & vbLf)
        Console.WriteLine($"{cases.Count} busy cases")
        Return 0
    End Function
End Module
