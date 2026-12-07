' rs-table: ARDOP_Win's ReedSoloman8.RSDecode on corrupted codewords, so a
' port can match the decoder exactly, including what it does past its
' correction limit (reports failure, or "corrects" to a wrong codeword).
'
' For every (t, codeword length) ARDOP uses, plus a few others: codewords
' from RSEncode with 0 .. t + 4, 2t and 3t byte errors (distinct random
' positions, random non-zero XOR), three seeds each, and one all-random
' received word.  Plus lengths RSDecode rejects.  Each case records the
' received bytes, the returned bytes and blnCorrected.

Imports System.IO

Module RsTable
    Private Function Hex(bytes As Byte()) As String
        Dim sb As New System.Text.StringBuilder(bytes.Length * 2)
        For Each b In bytes
            sb.Append(b.ToString("X2"))
        Next
        Return sb.ToString()
    End Function

    Private Class XorShift
        Private state As UInteger
        Public Sub New(seed As UInteger)
            state = If(seed = 0UI, 1UI, seed)
        End Sub
        Public Function NextUInt() As UInteger
            state = state Xor (state << 13)
            state = state Xor (state >> 17)
            state = state Xor (state << 5)
            Return state
        End Function
        Public Function Below(n As Integer) As Integer
            Return CInt(NextUInt() Mod CUInt(n))
        End Function
    End Class

    Public Function Write(outFile As String, commit As String, runtime As String) As Integer
        ' (t, codeword length): control frames (2, 16); data frames by RS
        ' block; 600 baud blocks (25, 253); then generic ones.
        Dim configs As Integer(,) = {
            {2, 16}, {2, 23}, {4, 27}, {4, 43}, {8, 83}, {16, 99}, {18, 147}, {32, 195}, {25, 253},
            {1, 5}, {1, 255}, {8, 255}, {127, 255}}
        Dim rs As New ReedSoloman8()
        Dim cases As New List(Of Object)
        For c As Integer = 0 To configs.GetLength(0) - 1
            Dim t = configs(c, 0)
            Dim n = configs(c, 1)
            Dim counts As New List(Of Integer)
            For e As Integer = 0 To t + 4
                counts.Add(e)
            Next
            If 2 * t > t + 4 Then counts.Add(2 * t)
            If 3 * t > t + 4 AndAlso 3 * t <= n Then counts.Add(3 * t)
            For Each errors In counts
                If errors > n Then Continue For
                For seed As Integer = 1 To 3
                    Dim rng As New XorShift(CUInt(c * 7919 + errors * 104729 + seed * 1299709))
                    Dim message(n - 2 * t - 1) As Byte
                    For i As Integer = 0 To message.Length - 1
                        message(i) = CByte(rng.Below(256))
                    Next
                    rs.MaxCorrections = t
                    Dim codeword = rs.RSEncode(message)
                    Dim received = CType(codeword.Clone(), Byte())
                    Dim positions As New List(Of Integer)
                    While positions.Count < errors
                        Dim p = rng.Below(n)
                        If Not positions.Contains(p) Then positions.Add(p)
                    End While
                    For Each p In positions
                        received(p) = received(p) Xor CByte(1 + rng.Below(255))
                    Next
                    cases.Add(DecodeCase(rs, t, received, Hex(message), errors))
                Next
            Next
            ' One received word of random bytes.
            Dim noise As New XorShift(CUInt(c * 15485863 + 7))
            Dim junk(n - 1) As Byte
            For i As Integer = 0 To n - 1
                junk(i) = CByte(noise.Below(256))
            Next
            cases.Add(DecodeCase(rs, t, junk, Nothing, -1))
        Next
        ' Lengths RSDecode rejects: shorter than 2t + 1, longer than 255.
        cases.Add(DecodeCase(rs, 4, New Byte(7) {}, Nothing, -1))
        cases.Add(DecodeCase(rs, 4, New Byte(255) {}, Nothing, -1))

        Dim table As New Dictionary(Of String, Object) From {
            {"formatVersion", 1},
            {"source", "ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness rs-table on " & runtime},
            {"upstreamCommit", commit},
            {"recorded", DateTime.UtcNow.ToString("yyyy-MM-dd")},
            {"notes", "ReedSoloman8.RSDecode(receivedHex) with MaxCorrections = t. messageHex is the encoded message (null for random received words and length errors); errors is the number of corrupted bytes (-1: not from a codeword). decodedHex is the returned array, corrected is blnCorrected."},
            {"cases", cases}}
        File.WriteAllText(outFile, Json.Serialize(table, indent:=True) & vbLf)
        Console.WriteLine($"{cases.Count} RS decode cases")
        Return 0
    End Function

    Private Function DecodeCase(rs As ReedSoloman8, t As Integer, received As Byte(), messageHex As String, errors As Integer) As Dictionary(Of String, Object)
        rs.MaxCorrections = t
        Dim corrected As Boolean
        Dim decoded = rs.RSDecode(CType(received.Clone(), Byte()), corrected)
        Return New Dictionary(Of String, Object) From {
            {"t", t}, {"errors", errors}, {"messageHex", messageHex}, {"receivedHex", Hex(received)},
            {"decodedHex", Hex(decoded)}, {"corrected", corrected}}
    End Function
End Module
