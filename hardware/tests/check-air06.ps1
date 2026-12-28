# 独立检查导出的 AIR-06 文本，校验算法不调用固件代码。
param(
    [Parameter(Mandatory)][string]$Path,
    [Parameter(Mandatory)][ValidateSet(50,100)][int]$Hz,
    [switch]$ExportReplay
)
$ErrorActionPreference = 'Stop'
$table = foreach ($index in 0..255) {
    $value = $index -shl 8
    for ($bit = 0; $bit -lt 8; $bit++) {
        $poly = if ($value -band 32768) { 0x1021 } else { 0 }
        $value = (($value -shl 1) -bxor $poly) -band 65535
    }
    $value
}
$samples = [Collections.Generic.List[object]]::new()
$gaps = [Collections.Generic.List[object]]::new()
$next = 0
$opened = $false
$disconnected = $false
$control = @()
$pendingStatus = $null
$boundaries = @(0,0,0,0,0,0,(144*$Hz),(144*$Hz),(164*$Hz),(164*$Hz))
$lines = Get-Content -LiteralPath $Path
if ($lines[0] -cne '#SIMULATED replay=1 protocol=1.0-draft.2 firmware=0.0.0') { throw '回放来源或版本错误' }
for ($i = 1; $i -lt $lines.Count; $i++) {
    $line = $lines[$i]
    if ($pendingStatus -and !$line.StartsWith("<@S,")) { throw "缺少状态帧 $pendingStatus" }
    if ($line -ceq '#DISCONNECT') {
        if ($next -ne 140*$Hz -or $disconnected -or $opened) { throw '断开位置错误' }
        $disconnected = $true
        continue
    }
    if ($line -ceq '#OPEN') {
        if (!$disconnected) { throw '重连前未断开' }
        $opened = $true
        $disconnected = $false
        $next = 144*$Hz
        continue
    }
    if ($disconnected -or $line.Length -gt 130 -or $line -cnotmatch '^([<>])@([A-Z0-9.,]+)\*([0-9A-F]{4})\\n$') {
        throw "回放格式错误，行 $($i+1)"
    }
    $body = $Matches[2]
    $crc = 65535
    foreach ($char in $body.ToCharArray()) {
        $crc = (($crc -shl 8) -band 65535) -bxor $table[($crc -shr 8) -bxor [int]$char]
    }
    if ($crc.ToString('X4') -cne $Matches[3]) { throw "CRC 错误，行 $($i+1)" }
    if ($body.StartsWith('S,')) {
        if ($line[0] -ne '<' -or $body -cne $pendingStatus) { throw "状态帧错误 $body" }
        $pendingStatus = $null
        continue
    }
    if (!$body.StartsWith('D,')) {
        if ($control.Count -ge 10 -or $next -ne $boundaries[$control.Count]) { throw "控制帧位置错误 $body" }
        $control += "$($line[0])$body"
        continue
    }
    if ($next -eq 100*$Hz) { $next++ }
    $second = [math]::Floor($next/$Hz)
    $phase = ($next % $Hz)*100/$Hz
    $raw = if ($second -ge 20 -and $second -lt 40) { 2048 }
           elseif ($second -ge 40 -and $second -lt 60) { 0 }
           elseif ($second -ge 60 -and $second -lt 80) { 4095 }
           elseif ($phase -lt 20) { 1800 + 25*$phase }
           else { 1800 + [math]::Floor((100-$phase)*6.25) }
    $flag = if ($raw -eq 0) { 1 } elseif ($raw -eq 4095) { 2 } else { 0 }
    $stamp = ($next+1)*1000000L/$Hz
    if ($line[0] -ne '<' -or $body -cne "D,1,1234ABCD,$next,$stamp,$raw,$flag") { throw "采样帧错误 $body" }
    if ($ExportReplay) {
        # 缺口用首个缺失槽到下一个有效槽的时间区间表示，序号两端均包含。
        $last = if ($samples.Count) { $samples[-1].seq } else { -1 }
        if ($next -gt $last+1) {
            $gaps.Add([ordered]@{missing_from_seq=$last+1; missing_to_seq=$next-1
                start_offset_ms=($last+2)*1000/$Hz; end_offset_ms=$stamp/1000})
        }
        $samples.Add([ordered]@{seq=$next; offset_ms=$stamp/1000; raw_adc=$raw; device_status="ADC_FLAG_$flag"})
    }
    $next++
    if ($next % $Hz -eq 0 -or $next -eq 100*$Hz+2 -or $next -eq 101*$Hz+1) {
        $fault = if ($next -gt 100*$Hz -and $next -le 101*$Hz) { 2 } else { 0 }
        $pendingStatus = "S,1,1234ABCD,$stamp,$Hz,1,$next,$fault"
    }
}
$expected = @('>C,1,1,HELLO','<I,1,1,SIM00001,1234ABCD,0.0.0,100,0,0',
    ">C,1,2,RATE,$Hz","<A,1,2,RATE,$Hz,0,0",'>C,1,3,START',"<A,1,3,START,$Hz,1,0",
    '>C,1,4,HELLO',"<I,1,4,SIM00001,1234ABCD,0.0.0,$Hz,1,144000000",
    '>C,1,5,STOP',"<A,1,5,STOP,$Hz,0,$(164*$Hz)")
if (!$opened -or $next -ne 164*$Hz -or ($expected -join '|') -cne ($control -join '|')) { throw '会话边界或命令应答错误' }
Write-Output "$Path  样本数 $(160*$Hz-1)，逐帧校验通过"

if ($ExportReplay) {
    if ($samples.Count -ne 160*$Hz-1 -or $gaps.Count -ne 2) { throw '导出样本或缺口数量错误' }
    $json = [IO.Path]::ChangeExtension($Path,'.json')
    if (Test-Path -LiteralPath $json) { throw "目标已存在 $json" }
    [ordered]@{
        format='pulselab.synthetic-replay'; formatVersion=1; origin='SIMULATED'; synthetic=$true
        scenario="AIR-06-$Hz"; sampling_rate_hz=$Hz; samples=$samples; gaps=$gaps
    } | ConvertTo-Json -Depth 5 -Compress | Set-Content -LiteralPath $json -Encoding utf8NoBOM
    Write-Output "合成回放 $json"
}
