@echo off
setlocal
set "lab=%LOCALAPPDATA%\PulseLabHardware\build-controls\build\bin\PulseLabHardware.exe"
if defined PULSELAB_HARDWARE_EXE set "lab=%PULSELAB_HARDWARE_EXE%"
if not defined PULSELAB_QT_DIR set "PULSELAB_QT_DIR=C:\APP\conda\envs\llm\Library"
set "PATH=%PULSELAB_QT_DIR%\bin;%PATH%"
set "QT_PLUGIN_PATH=%PULSELAB_QT_DIR%\lib\qt6\plugins"
if not exist "%QT_PLUGIN_PATH%" set "QT_PLUGIN_PATH=%PULSELAB_QT_DIR%\plugins"
set "QT_QPA_PLATFORM=windows"
if not defined QT_SCALE_FACTOR set "QT_SCALE_FACTOR=0.85"
if not exist "%lab%" (
    echo PulseLabHardware.exe not found. Build the PulseLabHardware target first.
    pause
    exit /b 1
)
start "" "%lab%"
