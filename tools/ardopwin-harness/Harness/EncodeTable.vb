' encode-table: ARDOP_Win's byte-level encoders on edge-case inputs (no
' audio).  The 137 frame vectors cover one full payload per frame type; this
' table adds partial and oversized payloads, other session IDs, every
' DataACK/DataNAK quality, ConAck timings, PingAck S:N/quality, callsign
' SSIDs, grid lengths and bandwidth strings, so a port can match the
' encoders byte for byte, quirks included.
'
' Each result is encodedHex (or the packed/decoded value), or null with
' "error" = "Nothing" (upstream returned Nothing) or the exception type.

Imports System.IO

Module EncodeTable
    Private Function Row(ParamArray pairs As Object()) As Dictionary(Of String, Object)
        Dim d As New Dictionary(Of String, Object)
        For i As Integer = 0 To pairs.Length - 2 Step 2
            d(CStr(pairs(i))) = pairs(i + 1)
        Next
        Return d
    End Function

    ' Runs an upstream encoder and stores encodedHex / error in the row.
    Private Function Encoded(row As Dictionary(Of String, Object), encode As Func(Of Byte())) As Dictionary(Of String, Object)
        Try
            Dim bytes = encode()
            row("encodedHex") = If(bytes Is Nothing, Nothing, Hex(bytes))
            If bytes Is Nothing Then row("error") = "Nothing"
        Catch ex As Exception
            row("encodedHex") = Nothing
            row("error") = ex.GetType().Name
        End Try
        Return row
    End Function

    Private Function Hex(bytes As Byte()) As String
        Dim sb As New System.Text.StringBuilder(bytes.Length * 2)
        For Each b In bytes
            sb.Append(b.ToString("X2"))
        Next
        Return sb.ToString()
    End Function

    Private Function Payload(frameType As Byte, length As Integer) As Byte()
        ' xorshift32 seeded by type and length; deterministic.
        Dim state As UInteger = &H9E3779B9UI Xor (CUInt(frameType) * &H1000193UI) Xor CUInt((CULng(length) * &H85EBCA6BUL) And &HFFFFFFFFUL)
        If state = 0 Then state = 1
        Dim bytes(length - 1) As Byte
        For i As Integer = 0 To length - 1
            state = state Xor (state << 13)
            state = state Xor (state >> 17)
            state = state Xor (state << 5)
            bytes(i) = CByte(state And &HFF)
        Next
        Return bytes
    End Function

    Public Function Write(tnc As ARDOP_Win1.Main, outFile As String, commit As String, runtime As String) As Integer
        Dim info As New FrameInfo()
        Dim name As String = ""
        Dim table As New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness encode-table on " & runtime},
            {"upstreamCommit", commit},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")}}

        ' Data frames: partial, full and oversized payloads; full payloads
        ' also under other session IDs.
        Dim data As New List(Of Object)
        For t As Integer = 0 To 255
            Dim ft As Byte = CByte(t)
            If Not info.IsDataFrame(ft) Then Continue For
            Dim blnOdd As Boolean, intNumCar, intBaud, intDataLen, intRSLen As Integer
            Dim strMod As String = "", strType As String = ""
            info.FrameInfo(ft, blnOdd, intNumCar, strMod, intBaud, intDataLen, intRSLen, strType)
            Dim capacity = intDataLen * intNumCar
            Dim block = If(intDataLen >= 600, intDataLen \ 3, intDataLen)
            Dim candidates As New List(Of Integer) From {1, 2, block - 1, block, block + 1, capacity - 1, capacity, capacity + 1, capacity + 7}
            If intDataLen >= 600 Then candidates.AddRange(New Integer() {2 * block - 1, 2 * block, 2 * block + 1})
            candidates.Sort()
            Dim lengths As New List(Of Integer)
            For Each n In candidates
                If Not lengths.Contains(n) Then lengths.Add(n)
            Next
            For Each n In lengths
                If n < 1 Then Continue For
                Dim sessions = If(n = capacity, New Byte() {&HFF, &H3F, &H0, &HA5}, New Byte() {&HFF})
                For Each sid In sessions
                    Dim p = Payload(ft, n)
                    Dim localSid = sid
                    data.Add(Encoded(Row("frameType", CInt(ft), "sessionId", CInt(sid), "payloadHex", Hex(p)),
                        Function()
                            stcConnection.bytSessionID = localSid
                            Dim copy = CType(p.Clone(), Byte())
                            If strMod = "4FSK" Then Return tnc.objMod.EncodeFSKData(ft, copy, name)
                            Return tnc.objMod.EncodePSK_QAM(ft, copy, name)
                        End Function))
                Next
            Next
        Next
        stcConnection.bytSessionID = &HFF
        table("data") = data

        Dim control As New List(Of Object)
        For t As Integer = 0 To 255
            Dim code = t
            control.Add(Encoded(Row("frameType", t, "sessionId", &H3F), Function() tnc.objMod.Encode4FSKControl(code, name, &H3F)))
        Next
        table("control") = control

        Dim acks As New List(Of Object), naks As New List(Of Object)
        For q As Integer = -5 To 105
            Dim qq = q
            For Each sid As Byte In New Byte() {&HFF, &H5A}
                Dim s = sid
                acks.Add(Encoded(Row("quality", q, "sessionId", CInt(sid)), Function() tnc.objMod.EncodeDATAACK(qq, name, s)))
                naks.Add(Encoded(Row("quality", q, "sessionId", CInt(sid)), Function() tnc.objMod.EncodeDATANAK(qq, name, s)))
            Next
        Next
        table("dataAck") = acks
        table("dataNak") = naks

        Dim conAcks As New List(Of Object)
        For Each code As Integer In New Integer() {&H38, &H39, &H3A, &H3B, &H3C, &H3D}
            For Each ms As Integer In New Integer() {-4, -1, 0, 4, 5, 6, 14, 15, 16, 25, 35, 240, 245, 255, 300, 1000, 2545, 2549, 2550, 2551, 3000}
                Dim c = code, m = ms
                conAcks.Add(Encoded(Row("frameType", code, "receivedLeaderMs", ms, "sessionId", &H3F),
                                    Function() tnc.objMod.EncodeConACKwTiming(c, m, name, &H3F)))
            Next
        Next
        table("conAck") = conAcks

        Dim pingAcks As New List(Of Object)
        For Each code As Integer In New Integer() {&H3C, &H3D}
            For Each sn As Integer In New Integer() {-15, -10, -1, 0, 5, 20, 21, 30}
                For Each q As Integer In New Integer() {-10, 0, 29, 30, 34, 35, 36, 45, 50, 55, 65, 95, 100, 120}
                    Dim c = code, s = sn, qq = q
                    pingAcks.Add(Encoded(Row("frameType", code, "snDb", sn, "quality", q),
                                         Function() tnc.objMod.EncodePingAck(c, s, qq, name)))
                Next
            Next
        Next
        table("pingAck") = pingAcks

        Dim pairs = New String()() {
            New String() {"W1AW", "K1ABC"}, New String() {"W1AW-1", "CQ"}, New String() {"K1ABC-12", "W1AW-A"},
            New String() {"w1aw", "k1abc-15"}, New String() {"BAD!", "W1AW"}, New String() {"X", "Y"},
            New String() {"W1AW", "cq"}, New String() {"X", "CQ"}, New String() {"W1AW-16", "K1ABC"},
            New String() {"W1AW ", " K1ABC"}, New String() {"VE3ABCD-9", "KH6XYZ-Z"}}
        Dim conReqs As New List(Of Object), pings As New List(Of Object)
        For Each bw In New String() {"200M", "200m", "500M", "500m", "1000M", "1000m", "2000M", "2000m", "200F", "200f",
                                     "500F", "1000F", "2000F", "2000f", "300M", "200MAX", "1000FORCED", ""}
            For Each pr In pairs
                Dim b = bw, a = pr(0), z = pr(1)
                conReqs.Add(Encoded(Row("caller", a, "target", z, "bandwidth", b),
                                    Function() tnc.objMod.EncodeARQConRequest(a, z, b, name)))
            Next
        Next
        For Each pr In pairs
            Dim a = pr(0), z = pr(1)
            pings.Add(Encoded(Row("caller", a, "target", z), Function() tnc.objMod.EncodePing(a, z, 1, name)))
        Next
        table("conRequest") = conReqs
        table("ping") = pings

        Dim ids As New List(Of Object)
        For Each callsign In New String() {"W1AW", "K1ABC-12", "W1AW-Z", "W1AW-G", "AB", "w1aw-3"}
            For Each grid In New String() {"FN31", "FN31pr", "FN31pr45", "", Nothing, "FN31pr45X", "fn31"}
                Dim c = callsign, g = grid
                ids.Add(Encoded(Row("callsign", c, "gridSquare", g), Function() tnc.objMod.Encode4FSKIDFrame(c, g, name)))
            Next
        Next
        table("idFrame") = ids

        Dim calls As New List(Of Object)
        For Each item In New String() {"W1AW", "w1aw", " W1AW ", "W1AW-0", "W1AW-9", "W1AW-10", "W1AW-15", "W1AW-16",
                                       "W1AW-A", "W1AW-G", "W1AW-H", "W1AW-z", "W1AW- 3", "W1AW-1.5", "W1AW-+3",
                                       "W1AW--1", "W1AW-AB", "W1AW-", "AB", "ABCDEFG", "ABCDEFGH", "ABCDEFGH-1",
                                       "AB-1", "A!B-1", "K1ABC/P", "CQ", "W1A W", "VE3ABCD-12"}
            Dim r = Row("text", item, "valid", CheckValidCallsignSyntax(item))
            Try
                Dim packed = CompressCallsign(item)
                r("compressedHex") = Hex(packed)
                r("decompressed") = DeCompressCallsign(packed)
            Catch ex As Exception
                r("compressedHex") = Nothing
                r("decompressed") = Nothing
                r("error") = ex.GetType().Name
            End Try
            calls.Add(r)
        Next
        table("callsigns") = calls

        Dim grids As New List(Of Object)
        For Each item In New String() {"FN31", "fn31pr", "FN31PR45", "", "FN31pr45X", " FN31", "IO91wm"}
            Dim r = Row("text", item)
            Dim packed = CompressGridSquare(item)
            r("compressedHex") = If(packed Is Nothing, Nothing, Hex(packed))
            r("decompressed") = If(packed Is Nothing, Nothing, DeCompressGridSquare(packed))
            grids.Add(r)
        Next
        table("grids") = grids

        File.WriteAllText(outFile, Json.Serialize(table, indent:=True) & vbLf)
        Dim total = data.Count + control.Count + acks.Count + naks.Count + conAcks.Count + pingAcks.Count +
                    conReqs.Count + pings.Count + ids.Count + calls.Count + grids.Count
        Console.WriteLine($"{total} encoder cases written to {outFile}")
        Return 0
    End Function
End Module
