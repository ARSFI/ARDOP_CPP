' The Main.vb members ProcessCommandFromHost reaches (host-script).  The
' sound card, rig control and form menus are not part of the harness: these
' record the call and keep the state the command reads back.

Partial Public Class Main
    Public objRadio As Radio = Nothing
    Public blnCodecStarted As Boolean = True  ' Main_Load starts the codec
    Public blnClosing As Boolean = False
    Public ReadOnly RadioMenu As New MenuItemShim()
    Public ReadOnly SetupMenu As New MenuItemShim()
    Public ReadOnly HostCalls As New List(Of String)

    Public Class MenuItemShim
        Public Enabled As Boolean = True
    End Class

    ' Main.CaptureDevices / PlaybackDevices: the DirectSound device names,
    ' comma separated.  Fixed names here.
    Public ReadOnly Property CaptureDevices() As String
        Get
            Return "MICROPHONE (USB AUDIO CODEC),LINE IN (REALTEK AUDIO)"
        End Get
    End Property

    Public ReadOnly Property PlaybackDevices() As String
        Get
            Return "SPEAKERS (USB AUDIO CODEC),SPEAKERS (REALTEK AUDIO)"
        End Get
    End Property

    Public Function StartCodec(ByRef strFault As String) As Boolean
        HostCalls.Add("StartCodec")
        blnCodecStarted = True
        Return True
    End Function

    Public Function StopCodec(ByRef strFault As String) As Boolean
        HostCalls.Add("StopCodec")
        blnCodecStarted = False
        Return True
    End Function

    Public Sub InitializeLatencyCalcs()
        HostCalls.Add("InitializeLatencyCalcs")
    End Sub

    Public Sub SendID(blnEnableCWID As Boolean)
        HostCalls.Add("SendID " & blnEnableCWID.ToString)
    End Sub

    Public Sub Send5Sec50BaudTwoTone()
        HostCalls.Add("Send5Sec50BaudTwoTone")
    End Sub

    Public Sub SetNewRadio()
        HostCalls.Add("SetNewRadio")
        objRadio = New Radio(Me)
    End Sub
End Class

' Radio.vb drives a rig over a serial port.  Only the model list is
' upstream's (upstream/RadioModels.vb); port set-up always succeeds.
Partial Public Class Radio
    Private ReadOnly objMain As Main

    Public Sub New(objRef As Main)
        objMain = objRef
    End Sub

    Public Function InitRadioPorts() As Boolean
        objMain.HostCalls.Add("InitRadioPorts")
        Return True
    End Function

    Public Sub SetFilter()
        objMain.HostCalls.Add("SetFilter")
    End Sub

    Public Sub SetDialFrequency(ByVal intDial As Integer)
        objMain.HostCalls.Add("SetDialFrequency " & intDial.ToString)
    End Sub
End Class
