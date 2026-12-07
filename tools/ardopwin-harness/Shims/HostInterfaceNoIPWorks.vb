' Stand-in for HostInterfaceNoIPWorks.vb: records what the TNC would send
' to its host instead of writing to TCP.  ProcessCommandFromHost itself is
' upstream's, lifted verbatim into upstream/HostCommands.vb (host-script).

Partial Public Class HostInterfaceNoIPWorks
    Private ReadOnly objMain As Main

    Public ReadOnly Commands As New List(Of String)
    Public ReadOnly DataBlocks As New List(Of Byte())
    ' What SendCommandToHost puts on the wire: strText.Trim.ToUpper (the CR
    ' and, for TCP, no CRC follow).
    Public ReadOnly Wire As New List(Of String)

    ' Fields ProcessCommandFromHost uses.
    Private blnInitializing As Boolean = False
    Private blnProcessingCmd As Boolean = False
    Private strLastCommandToHost As String = ""
    Private ReadOnly tmrPollQueue As New Timers.Timer

    Public Sub New(objRef As Main)
        objMain = objRef
    End Sub

    Public ReadOnly Property HostConnected As Boolean
        Get
            Return True
        End Get
    End Property

    Public Sub SendCommandToHost(strText As String)
        Commands.Add(strText)
        Wire.Add(strText.Trim.ToUpper)
        strLastCommandToHost = strText.Trim.ToUpper
    End Sub

    Public Function SendDataToHost(bytData() As Byte) As Boolean
        DataBlocks.Add(CType(bytData.Clone(), Byte()))
        Return True
    End Function
End Class
