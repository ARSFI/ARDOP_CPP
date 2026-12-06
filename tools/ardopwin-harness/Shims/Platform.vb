' Minimal stand-ins for the Windows-only types Globals.vb references
' (System.Windows.Forms.Application, Managed DirectX DirectSound).

Public Class Application
    ' Upstream: Application.StartupPath.  Must not contain "debug": several
    ' decoders change behaviour when the executable path contains it.
    Public Shared ReadOnly Property StartupPath As String
        Get
            Return "harness"
        End Get
    End Property

    Public Shared ReadOnly Property ExecutablePath As String
        Get
            Return "harness\ardopwin-harness.exe"
        End Get
    End Property

    ' Version the shimmed upstream build reports (AssemblyInfo.vb at bc11cb3).
    Public Shared ReadOnly Property ProductVersion As String
        Get
            Return "1.0.2.9"
        End Get
    End Property

    Public Shared ReadOnly Property ProductName As String
        Get
            Return "ARDOP_Win"
        End Get
    End Property

    Public Shared Sub DoEvents()
    End Sub
End Class

Namespace Global.Microsoft.DirectX
End Namespace

Namespace Global.Microsoft.DirectX.DirectSound
    Public Class DeviceInformation
        Public Description As String = ""
        Public ModuleName As String = ""
        Public DriverGuid As Guid = Guid.Empty
    End Class

    Public Class DevicesCollection
        Inherits List(Of DeviceInformation)
    End Class

    Public Class CaptureDevicesCollection
        Inherits List(Of DeviceInformation)
    End Class
End Namespace

' System.Drawing.Bitmap is Windows-only on .NET.  The constellation routines
' lifted from Main.vb draw into one; drawing is discarded.
Public Class Bitmap
    Public ReadOnly Property Width As Integer
    Public ReadOnly Property Height As Integer

    Public Sub New(w As Integer, h As Integer)
        Width = w
        Height = h
    End Sub

    Public Sub SetPixel(x As Integer, y As Integer, c As System.Drawing.Color)
        ' Upstream would throw for out-of-range pixels; keep that behaviour.
        If x < 0 OrElse y < 0 OrElse x >= Width OrElse y >= Height Then Throw New ArgumentOutOfRangeException(NameOf(x))
    End Sub
End Class

' My.Computer.FileSystem as used by INIFile.vb.
Namespace My
    Public Module MyComputerShim
        Public ReadOnly Property Computer As New ComputerShim()
    End Module

    Public Class ComputerShim
        Public ReadOnly Property FileSystem As New FileSystemShim()
    End Class

    Public Class FileSystemShim
        Public Function FileExists(path As String) As Boolean
            Return IO.File.Exists(path)
        End Function

        Public Function ReadAllText(path As String) As String
            Return IO.File.ReadAllText(path)
        End Function

        Public Sub WriteAllText(path As String, text As String, append As Boolean)
            If append Then IO.File.AppendAllText(path, text) Else IO.File.WriteAllText(path, text)
        End Sub
    End Class
End Namespace
