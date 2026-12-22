[CmdletBinding()]
param(
    [string]$Python = "python",
    [string]$IndexUrl = ""
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$DepsDir = Join-Path $ProjectRoot ".pydeps"
$Requirements = Join-Path $ProjectRoot "requirements.txt"

Write-Host "[setup] Installing pinned binary-only runtime requirements into $DepsDir"
$PipArgs = @(
    "-m", "pip", "install",
    "--disable-pip-version-check",
    "--only-binary=:all:",
    "--upgrade",
    "--target", $DepsDir,
    "--requirement", $Requirements
)
if (-not [string]::IsNullOrWhiteSpace($IndexUrl)) {
    $PipArgs += @("--index-url", $IndexUrl)
}

& $Python @PipArgs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Dependency installation failed. Check network/proxy settings and retry; a reachable mirror may be passed with -IndexUrl."
    exit $LASTEXITCODE
}

$PreviousPythonPath = $env:PYTHONPATH
try {
    $env:PYTHONPATH = $DepsDir
    & $Python -c "import PySide6, sqlite3, sys; from PySide6 import QtCore; print('[setup] Python', sys.version.split()[0], '| PySide6', PySide6.__version__, '| Qt', QtCore.qVersion(), '| SQLite', sqlite3.sqlite_version)"
    if ($LASTEXITCODE -ne 0) {
        Write-Error "Dependencies were installed but the runtime self-check failed."
        exit $LASTEXITCODE
    }
}
finally {
    $env:PYTHONPATH = $PreviousPythonPath
}

Write-Host "[setup] Ready. Start with: powershell -NoProfile -ExecutionPolicy Bypass -File .\run.ps1"
