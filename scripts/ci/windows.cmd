@echo off
rem CI's Windows build job (.github/workflows/ci.yml, "Windows (MSVC x64)")
rem on a Windows PC: configure, build and test the ci preset with MSVC.
rem
rem   scripts\ci\windows.cmd
rem
rem Needs Visual Studio 2022 17.10 or later (or its Build Tools) with the
rem C++ tools, CMake 3.25 or later and git on the PATH.  Logs are in
rem build\ci\ci-logs.  Exit status: 0 when every test passes.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo windows.cmd: Visual Studio is not installed ^(no vswhere.exe^) & exit /b 1)
set "VS="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo windows.cmd: no Visual Studio with the C++ tools & exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1

cd /d "%~dp0..\.."
set "LOGS=build\ci\ci-logs"
if not exist "%LOGS%" mkdir "%LOGS%"

cmake --preset ci > "%LOGS%\configure.log" 2>&1
if errorlevel 1 (echo ci: CONFIGURE FAILED & type "%LOGS%\configure.log" & exit /b 1)
findstr /c:"The CXX compiler identification" "%LOGS%\configure.log"
cmake --build --preset ci --parallel > "%LOGS%\build.log" 2>&1
if errorlevel 1 (echo ci: BUILD FAILED & findstr /i /c:" error " /c:"warning C" "%LOGS%\build.log" & exit /b 2)
echo build ok
ctest --preset ci > "%LOGS%\test.log" 2>&1
set RC=%ERRORLEVEL%
findstr /c:"tests passed" /c:"tests failed" /c:"(Failed)" /c:"Not Run" /c:"Timeout" "%LOGS%\test.log"
if %RC%==0 (echo == ci: PASS) else (echo == ci: FAIL ^(ctest exit %RC%, %LOGS%\test.log^))
exit /b %RC%
