<#
.SYNOPSIS
Puts ARDOP_CPP in place of ARDOP_Win in Winlink Express installs, or puts
ARDOP_Win back.

.DESCRIPTION
Winlink Express starts ARDOP_Win.exe from its own install folder.  -Install
copies ARDOP_CPP's launcher there under that name (the ARDOP_Win.exe beside
this script, the one in ARDOP_CPP's bin folder) and writes ardop-cpp.target
beside it, naming the ARDOP_CPP program to start (default: ardop-gui.exe
beside this script).  The launcher starts it with Winlink Express's own
arguments and --data-dir <the install folder>, so each install keeps its own
"ARDOP_Win TNC.ini" and Logs folder, as ARDOP_Win does.

The install's ARDOP_Win.exe is first kept as ARDOP_Win.exe.before-ardop-cpp
(once: an existing copy is never overwritten).  -Restore copies it back and
removes ardop-cpp.target; the INI and the logs stay.

Refuses while ARDOP_Win or ARDOP_CPP runs (Winlink Express starts it for an
ARDOP session: close those first).  Prints each install's ARDOP_Win.exe
product, version and SHA-256 afterwards.

.EXAMPLE
.\use-ardop-cpp.ps1 -Install 'C:\RMS Express', 'C:\RMS Express 2'

.EXAMPLE
.\use-ardop-cpp.ps1 -Restore 'C:\RMS Express', 'C:\RMS Express 2'
#>
[CmdletBinding(DefaultParameterSetName = 'Install')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Install')][string[]]$Install,
    [Parameter(Mandatory, ParameterSetName = 'Restore')][string[]]$Restore,
    # The ARDOP_CPP program the launcher starts (ardop-gui.exe or ardop-tnc.exe;
    # default: ardop-gui.exe beside this script).
    [Parameter(ParameterSetName = 'Install')][string]$Program
)
$ErrorActionPreference = 'Stop'
# The default is set here, not in param(): Windows PowerShell 5.1 started
# with "powershell -File" leaves $PSScriptRoot empty in parameter defaults.
if (-not $Program) { $Program = Join-Path $PSScriptRoot 'ardop-gui.exe' }

$backupName = 'ARDOP_Win.exe.before-ardop-cpp'
$targetName = 'ardop-cpp.target'

function Test-Launcher([string]$exe) {
    (Test-Path $exe) -and (Get-Item $exe).VersionInfo.ProductName -eq 'ARDOP_CPP'
}

foreach ($name in 'ARDOP_Win', 'ardop-gui', 'ardop-tnc') {
    if (Get-Process $name -ErrorAction SilentlyContinue) {
        throw "$name is running: close the ARDOP sessions (and ARDOP_CPP) first"
    }
}

$folders = if ($PSCmdlet.ParameterSetName -eq 'Install') { $Install } else { $Restore }
if ($PSCmdlet.ParameterSetName -eq 'Install') {
    $launcher = Join-Path $PSScriptRoot 'ARDOP_Win.exe'
    if (-not (Test-Launcher $launcher)) { throw "$launcher is not ARDOP_CPP's launcher" }
    $Program = (Resolve-Path $Program).Path
}

foreach ($folder in $folders) {
    $exe = Join-Path $folder 'ARDOP_Win.exe'
    $backup = Join-Path $folder $backupName
    $target = Join-Path $folder $targetName
    if ($PSCmdlet.ParameterSetName -eq 'Install') {
        if (-not (Test-Path $backup)) {
            if (-not (Test-Path $exe)) { throw "$exe not found: is $folder a Winlink Express install?" }
            if (Test-Launcher $exe) { throw "$exe is already ARDOP_CPP's launcher, and there is no $backupName" }
            Copy-Item $exe $backup
        }
        Copy-Item $launcher $exe -Force
        # UTF-8 without a byte order mark (the launcher skips one anyway).
        [System.IO.File]::WriteAllText($target, $Program + "`r`n", (New-Object System.Text.UTF8Encoding $false))
    } else {
        if (-not (Test-Path $backup)) { throw "no $backup to restore" }
        Copy-Item $backup $exe -Force
        Remove-Item $target -ErrorAction SilentlyContinue
    }
    $info = (Get-Item $exe).VersionInfo
    '{0}: {1} {2} sha256 {3}' -f $exe, $info.ProductName, $info.FileVersion,
        (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower()
    if ($PSCmdlet.ParameterSetName -eq 'Install') { "  starts $Program" }
}
