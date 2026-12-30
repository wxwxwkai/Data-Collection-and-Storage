#requires -Version 5.1
<#
Build and run the native PulseLab desktop application.

Examples:
  powershell -ExecutionPolicy Bypass -File scripts\pulselab.ps1 configure
  powershell -ExecutionPolicy Bypass -File scripts\pulselab.ps1 build -Configuration Debug
  powershell -ExecutionPolicy Bypass -File scripts\pulselab.ps1 run
  powershell -ExecutionPolicy Bypass -File scripts\pulselab.ps1 test
  powershell -ExecutionPolicy Bypass -File scripts\pulselab.ps1 capture
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet("configure", "build", "run", "test", "capture")]
    [string]$Action = "build",

    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",

    [string]$Target = "",

    [switch]$Clean,

    [string]$OutputDir = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$softwareRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
$buildDir = Join-Path $softwareRoot "build\windows"
$cache = Join-Path $buildDir "CMakeCache.txt"
$defaultQt = Join-Path $softwareRoot ".qt\6.8.3\msvc2022_64"
$qtDir = $defaultQt
if (-not [string]::IsNullOrWhiteSpace($env:PULSELAB_QT_DIR)) {
    $qtDir = $env:PULSELAB_QT_DIR
}
else {
    if (Test-Path -LiteralPath $cache -PathType Leaf) {
        $qtEntry = Select-String -LiteralPath $cache -Pattern '^Qt6_DIR:PATH=(.+)$' | Select-Object -First 1
        if ($qtEntry) {
            $prefix = $qtEntry.Matches[0].Groups[1].Value -replace '[/\\]lib[/\\]cmake[/\\]Qt6$', ''
            if (Test-Path -LiteralPath "$prefix\bin\Qt6Core.dll") { $qtDir = $prefix }
        }
    }
    if (!(Test-Path -LiteralPath "$qtDir\bin\Qt6Core.dll") -and $env:CONDA_PREFIX) {
        $qtDir = Join-Path $env:CONDA_PREFIX "Library"
    }
}
$qtDir = [System.IO.Path]::GetFullPath($qtDir)

if (-not (Test-Path -LiteralPath (Join-Path $qtDir "bin\Qt6Core.dll") -PathType Leaf)) {
    throw "Qt 6.8+ MSVC x64 was not found at '$qtDir'. Set PULSELAB_QT_DIR to the parent of bin."
}

function Find-CMake {
    if (-not [string]::IsNullOrWhiteSpace($env:PULSELAB_CMAKE)) {
        return $env:PULSELAB_CMAKE
    }
    $command = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($null -ne $command) {
        return $command.Source
    }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $installs = & $vswhere -all -prerelease -products '*' -version '[18,19)' -property installationPath
        foreach ($install in $installs) {
            $candidate = Join-Path $install "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
            if (Test-Path -LiteralPath $candidate) { return $candidate }
        }
    }
    foreach ($year in @("18", "2022")) {
        foreach ($edition in @("Community", "Professional", "Enterprise", "BuildTools")) {
            $candidate = Join-Path $env:ProgramFiles (
                "Microsoft Visual Studio\{0}\{1}\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" -f $year, $edition)
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                return $candidate
            }
        }
    }
    throw "CMake was not found. Install the Visual Studio C++ CMake tools or set PULSELAB_CMAKE."
}

$cmake = Find-CMake
$configKey = $Configuration.ToLowerInvariant()
$env:PATH = (Join-Path $qtDir "bin") + ";" + $env:PATH

function Invoke-Configure {
    Write-Host "[PulseLab] Configure: Qt = $qtDir"
    Push-Location -LiteralPath $softwareRoot
    try {
        & $cmake --preset windows "-DCMAKE_PREFIX_PATH=$qtDir"
        $code = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    if ($code -ne 0) { throw "CMake configure failed with exit code $code." }
}

function Invoke-Build {
    param([string]$BuildTarget = "")
    if (-not (Test-Path -LiteralPath (Join-Path $buildDir "CMakeCache.txt") -PathType Leaf)) {
        Invoke-Configure
    }
    $arguments = @("--build", "--preset", "windows-$configKey")
    if (-not [string]::IsNullOrWhiteSpace($BuildTarget)) {
        $arguments += @("--target", $BuildTarget)
    }
    if ($Clean) {
        $arguments += "--clean-first"
    }
    Write-Host "[PulseLab] Build: $Configuration"
    Push-Location -LiteralPath $softwareRoot
    try {
        & $cmake @arguments
        $code = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    if ($code -ne 0) { throw "CMake build failed with exit code $code." }
}

function Enable-QtRuntime {
    $env:QT_PLUGIN_PATH = Join-Path $qtDir "plugins"
    if (!(Test-Path -LiteralPath "$env:QT_PLUGIN_PATH\platforms\qwindows.dll")) {
        $env:QT_PLUGIN_PATH = Join-Path $qtDir "lib\qt6\plugins"
    }
}

switch ($Action) {
    "configure" {
        Invoke-Configure
    }
    "build" {
        Invoke-Build $Target
    }
    "run" {
        Invoke-Build "PulseLab"
        if (-not $env:QT_QPA_PLATFORM) {
            $env:QT_QPA_PLATFORM = "windows"
        }
        Enable-QtRuntime
        $exe = Join-Path $buildDir "bin\$Configuration\PulseLab.exe"
        Write-Host "[PulseLab] Launch: $exe"
        & $exe
        exit $LASTEXITCODE
    }
    "test" {
        foreach ($testTarget in @("tst_monitor_controls", "tst_ui_smoke", "tst_auth", "tst_directory", "tst_acquisition", "tst_processing", "tst_storage")) {
            Invoke-Build $testTarget
        }
        Enable-QtRuntime
        $env:QT_QPA_PLATFORM = "offscreen"
        $env:QT_SCALE_FACTOR = "1"
        $ctest = Join-Path (Split-Path -Parent $cmake) "ctest.exe"
        if (-not (Test-Path -LiteralPath $ctest -PathType Leaf)) {
            throw "ctest.exe was not found beside CMake at '$ctest'."
        }
        Write-Host "[PulseLab] Test: $Configuration (Qt offscreen platform)"
        Push-Location -LiteralPath $softwareRoot
        try {
            & $ctest --preset "windows-$configKey"
            $code = $LASTEXITCODE
        }
        finally {
            Pop-Location
        }
        exit $code
    }
    "capture" {
        Invoke-Build "pulse_preview_capture"
        if ([string]::IsNullOrWhiteSpace($OutputDir)) {
            $OutputDir = Join-Path $softwareRoot "docs\previews"
        }
        Enable-QtRuntime
        $env:QT_QPA_PLATFORM = "windows"
        if (-not $env:QT_SCALE_FACTOR) {
            $env:QT_SCALE_FACTOR = "1"
        }
        $exe = Join-Path $buildDir "bin\$Configuration\pulse_preview_capture.exe"
        Write-Host "[PulseLab] Render native widgets: $OutputDir"
        & $exe -o $OutputDir
        exit $LASTEXITCODE
    }
}
