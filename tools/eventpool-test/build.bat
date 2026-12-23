@echo off
rem Builds and runs eventpool_test.exe: src\EventPoolCore.h on a model of Fallout 4's input event pool (std only, no game).
rem %1 = output folder (default C:\b\mgl-eventpooltest). Exit 0 when every check passes.
setlocal
set "OUT=%~1"
if "%OUT%"=="" set "OUT=C:\b\mgl-eventpooltest"
call "%~dp0..\desktop-harness\vcvars.bat" || exit /b 1
set "ROOT=%~dp0..\.."
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /EHsc /W4 /WX /O2 /MD /utf-8 /I "%ROOT%\src" "%~dp0eventpool_test.cpp" /Fo"%OUT%\\" /Fe"%OUT%\eventpool_test.exe" || exit /b 1
"%OUT%\eventpool_test.exe"
exit /b %ERRORLEVEL%
