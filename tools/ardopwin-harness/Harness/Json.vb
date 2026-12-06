Imports System.Globalization
Imports System.Text

' A small JSON writer (System.Text.Json is not available on .NET Framework 3.5).
' Handles the types the harness emits: dictionaries (insertion order kept),
' lists, strings, booleans and integers.
Module Json
    Public Function Serialize(value As Object, Optional indent As Boolean = False) As String
        Dim sb As New StringBuilder()
        Write(sb, value, indent, 0)
        Return sb.ToString()
    End Function

    Private Sub Write(sb As StringBuilder, value As Object, indent As Boolean, level As Integer)
        If value Is Nothing Then
            sb.Append("null")
        ElseIf TypeOf value Is String Then
            WriteString(sb, DirectCast(value, String))
        ElseIf TypeOf value Is Boolean Then
            sb.Append(If(DirectCast(value, Boolean), "true", "false"))
        ElseIf TypeOf value Is Integer OrElse TypeOf value Is Long OrElse TypeOf value Is Short OrElse TypeOf value Is Byte Then
            sb.Append(Convert.ToInt64(value).ToString(CultureInfo.InvariantCulture))
        ElseIf TypeOf value Is Dictionary(Of String, Object) Then
            Dim d = DirectCast(value, Dictionary(Of String, Object))
            sb.Append("{")
            Dim first = True
            For Each kv In d
                If Not first Then sb.Append(",")
                first = False
                NewLine(sb, indent, level + 1)
                WriteString(sb, kv.Key)
                sb.Append(If(indent, ": ", ":"))
                Write(sb, kv.Value, indent, level + 1)
            Next
            If d.Count > 0 Then NewLine(sb, indent, level)
            sb.Append("}")
        ElseIf TypeOf value Is IEnumerable Then
            sb.Append("[")
            Dim first = True
            For Each item In DirectCast(value, IEnumerable)
                If Not first Then sb.Append(If(indent, ", ", ","))
                first = False
                Write(sb, item, indent, level + 1)
            Next
            sb.Append("]")
        Else
            Throw New ArgumentException("unsupported JSON value: " & value.GetType().Name)
        End If
    End Sub

    Private Sub NewLine(sb As StringBuilder, indent As Boolean, level As Integer)
        If indent Then sb.Append(vbLf).Append(New String(" "c, 2 * level))
    End Sub

    Private Sub WriteString(sb As StringBuilder, s As String)
        sb.Append(""""c)
        For Each ch In s
            Select Case ch
                Case """"c : sb.Append("\""")
                Case "\"c : sb.Append("\\")
                Case vbLf(0) : sb.Append("\n")
                Case vbCr(0) : sb.Append("\r")
                Case vbTab(0) : sb.Append("\t")
                Case Else
                    If AscW(ch) < 32 Then sb.Append("\u" & AscW(ch).ToString("x4")) Else sb.Append(ch)
            End Select
        Next
        sb.Append(""""c)
    End Sub
End Module
