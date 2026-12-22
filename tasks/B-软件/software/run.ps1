[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$AppArgs = @()
)

$ErrorActionPreference = "Stop"
$ProjectRoot = $PSScriptRoot
$DepsDir = Join-Path $ProjectRoot ".pydeps"
$SourceDir = Join-Path $ProjectRoot "src"

if (-not (Test-Path -LiteralPath (Join-Path $DepsDir "PySide6"))) {
    Write-Error "Project dependencies are missing. First run: powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup.ps1"
    exit 1
}

$PreviousPythonPath = $env:PYTHONPATH
if ([string]::IsNullOrEmpty($PreviousPythonPath)) {
    $env:PYTHONPATH = $SourceDir + [System.IO.Path]::PathSeparator + $DepsDir
}
else {
    $env:PYTHONPATH = $SourceDir + [System.IO.Path]::PathSeparator + $DepsDir + [System.IO.Path]::PathSeparator + $PreviousPythonPath
}

try {
    & python -m pulse_monitor @AppArgs
    exit $LASTEXITCODE
}
finally {
    $env:PYTHONPATH = $PreviousPythonPath
}
