@echo off
setlocal
cd /d "%~dp0"
set "viewer=%TEMP%\PulseStatus-%RANDOM%-%RANDOM%.exe"
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /main:PulseStatus /out:"%viewer%" PulseView.cs PulseAnalysis.cs PulseStatus.cs
if errorlevel 1 goto failed
"%viewer%" %1
if errorlevel 1 goto failed
exit /b 0
:failed
pause
exit /b 1
