' Stand-in for HostInterfaceNoIPWorks.vb: records what the TNC would send
' to its host instead of writing to TCP.

Public Class HostInterfaceNoIPWorks
    Private ReadOnly objMain As Main

    Public ReadOnly Commands As New List(Of String)
    Public ReadOnly DataBlocks As New List(Of Byte())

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
    End Sub

    Public Function SendDataToHost(bytData() As Byte) As Boolean
        DataBlocks.Add(CType(bytData.Clone(), Byte()))
        Return True
    End Function
End Class
