@echo off
setlocal
cd /d "%~dp0"
set "viewer=%TEMP%\PulseView-%RANDOM%-%RANDOM%.exe"
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /target:winexe /out:"%viewer%" PulseView.cs PulseAnalysis.cs
if errorlevel 1 (
  pause
  exit /b 1
)
start "" "%viewer%" %1
