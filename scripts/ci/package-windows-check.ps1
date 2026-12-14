# The checks of the Windows package, for package-windows.cmd, which has
# built it: the window offscreen from the build, then the ZIP unpacked with
# Qt off the PATH (its checksum, notices, SBOM, the packaged GUI starting,
# and the ARDOP_Win.exe launcher in a stand-in Winlink Express folder).
# Copies the ZIP, its .sha256 and SBOM to -Out when every check passes.
# Works in Windows PowerShell 5.1.
param(
    [Parameter(Mandatory = $true)][string]$Logs,
    [Parameter(Mandatory = $true)][string]$Qt,
    [Parameter(Mandatory = $true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
$script:failures = 0
function Check([string]$what, [bool]$ok) {
    if ($ok) { "   ok   $what" } else { "   FAIL $what"; $script:failures++ }
}
function Run([string]$file, [string[]]$arguments, [int]$seconds = 120) {
    $p = Start-Process -FilePath $file -ArgumentList $arguments -PassThru -NoNewWindow
    $null = $p.Handle  # without this, ExitCode can read $null after a -NoNewWindow start
    if (-not $p.WaitForExit($seconds * 1000)) { $p.Kill(); return 'TIMEOUT' }
    return $p.ExitCode
}
$python = if ($env:ARDOP_PYTHON) { $env:ARDOP_PYTHON } else { 'python' }
$cleanPath = $env:Path

"== the window offscreen, from the build (Qt on the PATH)"
$env:Path = "$Qt\bin;$cleanPath"
$exe = Join-Path $root 'build\ci\apps\ardop-gui\Release\ardop-gui.exe'
'' | Set-Content "$Logs\gui.ini"
$env:QT_QPA_PLATFORM = 'offscreen'
$env:ARDOP_GUI_SNAPSHOT = "$Logs\gui-Windows.png:4"; $env:ARDOP_GUI_SNAPSHOT_SETUP = '1'; $env:ARDOP_GUI_A11Y_DUMP = "$Logs\a11y-Windows.txt"
Check 'the window and the setup form' ((Run $exe @('--audio', 'null', '--port', '8600', '--ini', "`"$Logs\gui.ini`"", '--log', "`"$Logs\gui-Windows.log`"")) -eq 0)
$env:ARDOP_GUI_SNAPSHOT = "$Logs\radio-Windows.png:4"; $env:ARDOP_GUI_SNAPSHOT_SETUP = 'radio'; $env:ARDOP_GUI_A11Y_DUMP = "$Logs\a11y-radio-Windows.txt"
Check 'the radio form' ((Run $exe @('--audio', 'null', '--port', '8600', '--ini', "`"$Logs\gui.ini`"", '--log', "`"$Logs\gui-radio-Windows.log`"")) -eq 0)
Check 'snapshots written' ((Get-ChildItem $Logs -Filter '*-Windows*.png').Count -ge 3)
Remove-Item Env:QT_QPA_PLATFORM, Env:ARDOP_GUI_SNAPSHOT_SETUP, Env:ARDOP_GUI_A11Y_DUMP
$notices = Join-Path $root 'build\ci\apps\ardop-gui\licenses\Qt-third-party.md'
Check 'Qt notices generated, not the stand-in' (-not (Select-String -Path $notices -Pattern ARDOP_QT_ATTRIBUTIONS_MISSING -Quiet))

"== the package (Qt off the PATH)"
$env:Path = $cleanPath
$zip = Get-Item "$Logs\packages\ardop-cpp-*-Windows-x64.zip"
"   $($zip.Name)"
# CPack writes the .sha256 in text mode, so with CRLF here; sha256sum -c
# and shasum -c on Linux and macOS read the CR as part of the file name.
$sumFile = "$($zip.FullName).sha256"
$sum = (Get-Content $sumFile -Raw).Trim()
[IO.File]::WriteAllText($sumFile, "$sum`n")
$expected = ($sum -split '\s+')[0]
Check 'the ZIP matches its .sha256' ((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() -eq $expected)
Expand-Archive $zip -DestinationPath "$Logs\unpacked"
$top = (Get-ChildItem "$Logs\unpacked" -Directory)[0].FullName
$unwanted = 'opengl32sw.dll', 'd3dcompiler_47.dll', 'dxcompiler.dll', 'dxil.dll', 'icuuc.dll', 'vc_redist.x64.exe'
Check 'no unneeded third-party binaries' (-not ($unwanted | Where-Object { Test-Path "$top\bin\$_" }))
Check 'notices and licence texts' ((Test-Path "$top\licenses\Qt-third-party.md") -and (Test-Path "$top\licenses\LGPL-3.0.txt") -and (Test-Path "$top\licenses\qt-sbom\qtbase-*.spdx"))
"   " + (& "$top\bin\ardop-tnc.exe" --version 2>&1 | Select-Object -First 1)
Check 'ardop-tnc.exe runs' ($LASTEXITCODE -eq 0)
foreach ($program in 'ardop-tnc.exe', 'ardop-gui.exe') {
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$top\bin\$program"))
    Check "$program has the UTF-8 code page manifest" $text.Contains('activeCodePage')
}
'' | Set-Content "$Logs\package.ini"
$env:ARDOP_GUI_SNAPSHOT = "$Logs\package-Windows.png:4"
Check 'the packaged ardop-gui.exe starts and draws its window' (((Run "$top\bin\ardop-gui.exe" @('--audio', 'null', '--port', '8610', '--ini', "`"$Logs\package.ini`"", '--log', "`"$Logs\package-Windows.log`"")) -eq 0) -and (Test-Path "$Logs\package-Windows.png"))
Check 'SBOM inside the package = the one beside it' ((Get-FileHash "$top\ardop-cpp.cdx.json").Hash -eq (Get-FileHash "$($zip.FullName).cdx.json").Hash)
& $python (Join-Path $PSScriptRoot 'check-sbom.py') "$($zip.FullName).cdx.json" $top
Check 'SBOM lists every file with its hash' ($LASTEXITCODE -eq 0)

"== the ARDOP_Win.exe launcher in a stand-in Winlink Express folder"
$we = "$Logs\winlink"
New-Item -ItemType Directory $we | Out-Null
Copy-Item "$top\bin\ardop-tnc.exe" "$we\ARDOP_Win.exe"  # any program stands in for ARDOP_Win
powershell -NoProfile -ExecutionPolicy Bypass -File "$top\bin\use-ardop-cpp.ps1" -Install $we
Check 'use-ardop-cpp.ps1 -Install' (Test-Path "$we\ardop-cpp.target")
$env:ARDOP_GUI_SNAPSHOT = "$Logs\launcher-Windows.png:4"
Check 'the launcher starts the TNC as Winlink Express would' ((Run "$we\ARDOP_Win.exe" @('TCPIP', '8620', '127.0.0.1', '--audio', 'null')) -eq 0)
Check '  which drew its window and wrote its log there' ((Test-Path "$Logs\launcher-Windows.png") -and (Test-Path "$we\Logs\ARDOP_TNC_*.log"))
powershell -NoProfile -ExecutionPolicy Bypass -File "$top\bin\use-ardop-cpp.ps1" -Restore $we
Check 'use-ardop-cpp.ps1 -Restore' (((Get-FileHash "$we\ARDOP_Win.exe").Hash -eq (Get-FileHash "$top\bin\ardop-tnc.exe").Hash) -and -not (Test-Path "$we\ardop-cpp.target"))

if ($script:failures -gt 0) { "== $($script:failures) check(s) failed; nothing copied"; exit 1 }
New-Item -ItemType Directory -Force $Out | Out-Null
Copy-Item $zip.FullName, "$($zip.FullName).sha256", "$($zip.FullName).cdx.json" $Out
"== wrote $Out\$($zip.Name) (.sha256, .cdx.json)"
