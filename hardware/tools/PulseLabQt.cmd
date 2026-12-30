@echo off
setlocal
rem Canonical desktop entry: build/run the integrated PulseLab application.
for %%I in ("%~dp0..\..") do set "repo=%%~fI"
set "entry="
for /d %%D in ("%repo%\tasks\B-*") do (
    if exist "%%~fD\software\scripts\run.cmd" (
        set "entry=%%~fD\software\scripts\run.cmd"
        set "software=%%~fD\software"
    )
)
if not defined entry (
    echo PulseLab software entry was not found under "%repo%\tasks".
    pause
    exit /b 1
)

rem Optional secondary entry for the isolated teaching workbench:
rem   set PULSELAB_QT_TARGET=hardware
if /I "%PULSELAB_QT_TARGET%"=="hardware" goto hardware_lab
call "%entry%" %*
exit /b %errorlevel%

:hardware_lab
set "qtDir=%software%\.qt\6.8.3\msvc2022_64"
if defined PULSELAB_QT_DIR set "qtDir=%PULSELAB_QT_DIR%"
set "lab=%software%\build\windows\bin\Release\PulseLabHardware.exe"
if defined PULSELAB_HARDWARE_EXE set "lab=%PULSELAB_HARDWARE_EXE%"
if not exist "%qtDir%\bin\Qt6Core.dll" (
    echo Qt 6.8.3 runtime was not found at "%qtDir%".
    pause
    exit /b 1
)
if not exist "%lab%" (
    echo PulseLabHardware.exe was not found. Build the PulseLabHardware target first.
    pause
    exit /b 1
)
set "PATH=%qtDir%\bin;%PATH%"
set "QT_PLUGIN_PATH=%qtDir%\lib\qt6\plugins"
if exist "%qtDir%\plugins" set "QT_PLUGIN_PATH=%qtDir%\plugins"
set "QT_QPA_PLATFORM=windows"
if not defined QT_SCALE_FACTOR set "QT_SCALE_FACTOR=0.85"
echo [PulseLab] Launch: "%lab%"
start "" "%lab%" %*
exit /b 0
