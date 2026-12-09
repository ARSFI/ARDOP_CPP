@echo off
rem The Windows package (ardop-cpp-<version>-Windows-x64.zip, with its
rem .sha256 and SBOM) from this checkout, and the checks CI's "GUI Windows"
rem job makes of it (package-windows-check.ps1):
rem
rem   set ARDOP_QT=<Qt 6 prefix, e.g. C:\Qt\6.10.2\msvc2022_64>
rem   scripts\ci\package-windows.cmd <output folder>
rem
rem Needs what windows.cmd needs, and Python 3 on the PATH (or ARDOP_PYTHON
rem naming one) for the SBOM.  For a release, check out the tag first: the
rem package is named after "git describe".  Logs and window snapshots are
rem in build\ci-package\windows.  Not code-signed.
setlocal
if "%~1"=="" (echo usage: package-windows.cmd ^<output folder^> & exit /b 2)
if not defined ARDOP_QT (echo package-windows.cmd: set ARDOP_QT to a Qt 6 prefix & exit /b 2)
if not exist "%ARDOP_QT%\bin\windeployqt.exe" (echo package-windows.cmd: no Qt at %ARDOP_QT% & exit /b 2)
set "OUT=%~f1"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo package-windows.cmd: Visual Studio is not installed ^(no vswhere.exe^) & exit /b 1)
set "VS="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo package-windows.cmd: no Visual Studio with the C++ tools & exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1

cd /d "%~dp0..\.."
set "LOGS=%CD%\build\ci-package\windows"
if exist "%LOGS%" rmdir /s /q "%LOGS%"
mkdir "%LOGS%"

echo == Windows package, Qt %ARDOP_QT%
cmake --preset ci -DARDOP_BUILD_GUI=ON -DARDOP_BUILD_TESTS=OFF "-DCMAKE_PREFIX_PATH=%ARDOP_QT%" > "%LOGS%\configure.log" 2>&1
if errorlevel 1 (echo CONFIGURE FAILED & type "%LOGS%\configure.log" & exit /b 1)
cmake --build --preset ci --parallel > "%LOGS%\build.log" 2>&1
if errorlevel 1 (echo BUILD FAILED & findstr /i /c:" error " /c:"warning C" "%LOGS%\build.log" & exit /b 1)
echo    build ok
findstr /i /c:"warning C" "%LOGS%\build.log"
cpack --config build\ci\CPackConfig.cmake -C Release -B "%LOGS%\packages" > "%LOGS%\cpack.log" 2>&1
if errorlevel 1 (echo CPACK FAILED & type "%LOGS%\cpack.log" & exit /b 1)

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0package-windows-check.ps1" -Logs "%LOGS%" -Qt "%ARDOP_QT%" -Out "%OUT%"
exit /b %ERRORLEVEL%
