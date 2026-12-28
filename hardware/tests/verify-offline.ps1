# 只编译主机测试并生成合成回放，不探测串口，不写入仓库。
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("PulseOffline-" + [guid]::NewGuid()))
$header = Get-Content -Raw "$root/firmware/PulseMonitor/PulseProtocol.h"
if ($header -notmatch 'I,1,%lu,%s,%08X,(\d+\.\d+\.\d+),') { throw '无法读取固件握手版本' }
$fw = $Matches[1]
$protocol = Get-Content -Raw "$root/protocol/serial-v1.md"
if ($protocol -notmatch '版本 ([\d.]+-draft\.\d+)，') { throw '未找到协议草案号' }
$draft = $Matches[1]
$build = Get-Content -Raw "$root/docs/build-and-flash.md"
$cal = Get-Content -Raw "$root/docs/calibration.md"
if (!$protocol.Contains("[固件 $fw]") -or !$build.Contains("启动标记、$fw、") -or
    !$build.Contains("固件 $fw 已交叉编译") -or !$cal.Contains("目标固件 $fw。") -or
    !$cal.Contains("[串口协议 $draft]")) { throw '协议、烧录或校准说明与固件不一致' }
foreach ($name in 'firmware_test','transport_test','air06') {
    $exe = Join-Path $out.FullName "$name.exe"
    $includes = @()
    if ($name -eq 'transport_test') { $includes = @('-I', "$PSScriptRoot/stubs") }
    & g++.exe -std=c++17 -O2 -Wall -Wextra -Werror -pedantic @includes "$PSScriptRoot/$name.cpp" -o $exe
    if ($LASTEXITCODE -ne 0) { throw "$name 编译失败" }
    if ($name -ne 'air06') {
        & $exe
        if ($LASTEXITCODE -ne 0) { throw '固件回归失败' }
        continue
    }
    foreach ($hz in 50,100) {
        $path = Join-Path $out.FullName "SIMULATED-AIR-06-$hz.txt"
        & $exe $hz | Set-Content -LiteralPath $path -Encoding ascii
        if ($LASTEXITCODE -ne 0) { throw "生成 $hz Hz 回放失败" }
        & "$PSScriptRoot/check-air06.ps1" -Path $path -Hz $hz -ExportReplay
    }
}
