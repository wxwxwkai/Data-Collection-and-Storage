[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$DepsDir = Join-Path $ProjectRoot ".pydeps"
$SourceDir = Join-Path $ProjectRoot "src"

if (-not (Test-Path -LiteralPath (Join-Path $DepsDir "PySide6"))) {
    Write-Error "Project dependencies are missing. First run: powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup.ps1"
    exit 1
}

$PreviousPythonPath = $env:PYTHONPATH
$PreviousQtPlatform = $env:QT_QPA_PLATFORM
$PreviousQtFontDir = $env:QT_QPA_FONTDIR
$WindowsFontDir = if ($env:WINDIR) { Join-Path $env:WINDIR "Fonts" } else { "" }
try {
    if ([string]::IsNullOrEmpty($PreviousPythonPath)) {
        $env:PYTHONPATH = $SourceDir + [System.IO.Path]::PathSeparator + $DepsDir
    }
    else {
        $env:PYTHONPATH = $SourceDir + [System.IO.Path]::PathSeparator + $DepsDir + [System.IO.Path]::PathSeparator + $PreviousPythonPath
    }
    # Tests run headlessly; manual launching uses the normal Windows Qt platform plugin.
    $env:QT_QPA_PLATFORM = "offscreen"
    if ([string]::IsNullOrEmpty($PreviousQtFontDir) -and $WindowsFontDir -and (Test-Path -LiteralPath $WindowsFontDir -PathType Container)) {
        # The offscreen plugin needs an explicit font directory to render CJK text on Windows.
        $env:QT_QPA_FONTDIR = $WindowsFontDir
    }
    & python -m unittest discover -s $PSScriptRoot -p "test_*.py" -v
    exit $LASTEXITCODE
}
finally {
    $env:PYTHONPATH = $PreviousPythonPath
    $env:QT_QPA_PLATFORM = $PreviousQtPlatform
    $env:QT_QPA_FONTDIR = $PreviousQtFontDir
}
