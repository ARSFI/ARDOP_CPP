' Stand-in for ARDOP_Win's WinForms Main window (Main.vb, 1.0.2.9).
' Provides exactly the members the compiled upstream files use, with the
' same names and signatures.  Transmissions are captured instead of played.

Partial Public Class Main
    Public objMod As EncodeModulate
    Public objDemod As DemodulateDecode12K
    Public objProtocol As ARDOPprotocol
    Public objBusy As BusyDetector
    Public objHI As HostInterfaceNoIPWorks

    Public bytLastACKedDataFrameType As Byte = 0
    Public blnFramePending As Boolean = False
    Public blnLastPTT As Boolean = False

    ' Harness capture.
    Public ReadOnly SentFrames As New List(Of Int32())
    Public ReadOnly SentFrameNames As New List(Of String)
    Public ReadOnly SentFrameDelays As New List(Of Integer)

    Public Sub New()
        ' Field order of Main.vb: objDemod, objProtocol, objBusy are created
        ' with the form; objMod in Main_Load after InitializeFromIni.
        objHI = New HostInterfaceNoIPWorks(Me)
        objDemod = New DemodulateDecode12K(Me)
        objProtocol = New ARDOPprotocol(Me)
        objBusy = New BusyDetector(Me)
        ' Main_Load -> InitializeFromIni (MCB settings are applied by the
        ' caller beforehand), which ends with these three calls ...
        ClearTuningStats()
        ClearQualityStats()
        InitializeConnection()
        ' ... then Main_Load creates the modulator.
        objMod = New EncodeModulate(Me)
    End Sub

    Public ReadOnly Property SoundIsPlaying As Boolean
        Get
            Return False
        End Get
    End Property

    Public Function KeyPTT(ByVal blnPTT As Boolean) As Boolean
        blnLastPTT = blnPTT
        Return True
    End Function

    ' Main.SendFrame: upstream hands the filtered samples to CreateWaveStream
    ' and DirectSound.  Drive level is applied by the DirectSound volume, not
    ' to these samples, so they are the exact frame waveform.
    Public Sub SendFrame(intFilteredSamples() As Int32, strLastFileStream As String, Optional intDelayMs As Int32 = 0)
        SentFrames.Add(CType(intFilteredSamples.Clone(), Int32()))
        SentFrameNames.Add(strLastFileStream)
        SentFrameDelays.Add(intDelayMs)
        blnFramePending = True
    End Sub

    ' UpdatePhaseConstellation and Update4FSKConstellation come verbatim from
    ' Main.vb (upstream/MainConstellation.vb): they compute the quality figure.
    ' The 8FSK/16FSK versions are commented out upstream; these keep the
    ' (unused) calls in DemodulateDecode12K compiling.

    Friend Sub Update8FSKConstellation(ByRef intToneMags() As Int32, ByRef intQuality As Int32)
    End Sub

    Friend Sub Update16FSKConstellation(ByRef intToneMags() As Int32, ByRef intQuality As Int32)
    End Sub
End Class
