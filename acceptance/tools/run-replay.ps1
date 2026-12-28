# 在已加载 MSVC x64 的 PowerShell 中运行。使用 B 端 Release 静态库和相同的 Qt。
param(
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$ReplayDir,
    [string]$SourceDir = "$PSScriptRoot/../../tasks/B-软件/software",
    [ValidateSet('full','stop')][string]$Mode = 'full'
)
$ErrorActionPreference = 'Stop'
$qt = (Resolve-Path $QtRoot).Path
$build = (Resolve-Path $BuildDir).Path
$source = (Resolve-Path $SourceDir).Path
$inputDir = (Resolve-Path $ReplayDir).Path
$work = (New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("PulseCheck-" + [guid]::NewGuid()))).FullName
Write-Output "本次测试目录 $work"
$oldPath,$oldPlugin,$oldPlatform,$oldFonts = $env:PATH,$env:QT_PLUGIN_PATH,$env:QT_QPA_PLATFORM,$env:QT_QPA_FONTDIR
Push-Location $work
try {
    $env:QT_QPA_FONTDIR = "$env:WINDIR/Fonts"
    $env:PATH = "$qt/bin;$oldPath"
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:QT_PLUGIN_PATH = if (Test-Path "$qt/lib/qt6/plugins") { "$qt/lib/qt6/plugins" } else { "$qt/plugins" }
    $inc = if (Test-Path "$qt/include/qt6") { "$qt/include/qt6" } else { "$qt/include" }
    & cl.exe /nologo /utf-8 /EHsc /std:c++17 /Zc:__cplusplus /permissive- /MD /I "$source/src" /I $inc /I "$inc/QtCore" /I "$inc/QtSql" /I "$inc/QtGui" "$PSScriptRoot/replay_probe.cpp" /link "/LIBPATH:$build" "/LIBPATH:$qt/lib" pulselab_services.lib pulselab_processing.lib pulselab_storage.lib pulselab_datasource.lib pulselab_domain.lib Qt6Core.lib Qt6Gui.lib Qt6Sql.lib
    if ($LASTEXITCODE) { throw '验收程序编译失败' }
    $failures = @()
    foreach ($hz in 50,100) {
        $root = "$work/run$hz"
        & "$work/replay_probe.exe" $hz "$inputDir/SIMULATED-AIR-06-$hz.json" $root $Mode 2>&1 | Tee-Object -FilePath "$work/run$hz.log"
        if ($LASTEXITCODE) { $failures += "$hz Hz 退出码 $LASTEXITCODE" }
        if ($Mode -eq 'full') {
            $csv = Get-ChildItem "$root/exports" -Filter *.csv -ErrorAction SilentlyContinue
            try {
                & "$PSScriptRoot/check-export.ps1" -CsvPath $csv.FullName -ReplayPath "$inputDir/SIMULATED-AIR-06-$hz.json"
            } catch { $failures += "$hz Hz $($_.Exception.Message)" }
        }
        $db = "$root/db/pulselab.sqlite3"
        if (Test-Path $db) {
            if ($Mode -eq 'stop') {
                $open = & sqlite3.exe -readonly $db "SELECT count(*) FROM sessions WHERE status='RUNNING' OR ended_at_utc_ms IS NULL"
                if ($LASTEXITCODE -or $open -ne '0') { $failures += "$hz Hz 会话未收尾" }
            }
            Get-Content -Raw "$PSScriptRoot/audit-replay.sql" | & sqlite3.exe -readonly -header $db | Tee-Object -FilePath "$work/audit$hz.txt"
            if ($LASTEXITCODE) { $failures += "$hz Hz 查询失败" }
        }
    }
    if ($failures.Count) { throw ($failures -join '，') }
} finally {
    Pop-Location
    $env:QT_QPA_FONTDIR = $oldFonts
    $env:PATH,$env:QT_PLUGIN_PATH,$env:QT_QPA_PLATFORM = $oldPath,$oldPlugin,$oldPlatform
}
