' Stand-in for Logs.vb: keeps log lines in memory (upstream writes files).

Public Class Logs
    Public Shared ReadOnly Lines As New List(Of String)
    Public Shared Echo As Boolean = False

    Private Shared Sub Add(kind As String, text As String)
        SyncLock Lines
            Lines.Add(kind & ": " & text)
        End SyncLock
        If Echo Then Console.Error.WriteLine(kind & ": " & text)
    End Sub

    Public Shared Sub Exception(strText As String)
        Add("EXCEPTION", strText)
    End Sub

    Public Shared Sub WriteDebug(strText As String, Optional blnFlushToDisk As Boolean = False)
        Add("DEBUG", strText)
    End Sub

    Public Shared Sub WriteARQSession(strText As String, Optional blnTimeTag As Boolean = False)
        Add("ARQ", strText)
    End Sub
End Class
