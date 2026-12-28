# 核验 B 端 CSV 的字段数、来源和原码。使用 CSV 解析器保留引号和空列。
param([Parameter(Mandatory)][string]$CsvPath,[Parameter(Mandatory)][string]$ReplayPath)
$ErrorActionPreference = 'Stop'
$replay = Get-Content -Raw -LiteralPath $ReplayPath | ConvertFrom-Json
if ($replay.origin -cne 'SIMULATED' -or $replay.synthetic -ne $true) { throw '仅检查合成回放' }
Add-Type -AssemblyName Microsoft.VisualBasic
$parser = [Microsoft.VisualBasic.FileIO.TextFieldParser]::new((Resolve-Path $CsvPath).Path)
$parser.SetDelimiters(',')
$counts = @{RAW=0; PROCESSED=0; RESULT=0}
$wrongWidth = 0
$invalidBpm = 0
$phantomAck = 0
try {
    $header = $parser.ReadFields()
    while (!$parser.EndOfData) {
        $row = $parser.ReadFields()
        if ($row.Length -ne $header.Length) { $wrongWidth++ }
        if ($row[4] -cne 'SIMULATED' -or $row[5] -cne 'REPLAY') { throw '来源错误' }
        $kind = $row[0]
        if ($kind -in 'RAW','PROCESSED') {
            $sample = $replay.samples[$counts[$kind]]
            if (!$sample -or $row[8] -cne [string]$sample.seq -or $row[9] -cne [string]$sample.raw_adc) {
                throw "序号或原码不一致 $kind $($row[8])"
            }
        }
        if ($kind -eq 'RESULT' -and $row[11] -eq 'INVALID' -and $row[12]) { $invalidBpm++ }
        if ($kind -eq 'RESULT' -and !$row[20] -and $row[21]) { $phantomAck++ }
        $counts[$kind]++
    }
} finally { $parser.Close() }
Write-Output "表头 $($header.Length) 列，原始 $($counts.RAW)，滤波 $($counts.PROCESSED)，结果 $($counts.RESULT)，宽度错误 $wrongWidth，无效结果含数值 $invalidBpm，无确认人却有确认时间 $phantomAck"
if ($phantomAck -or $wrongWidth -or $invalidBpm -or !$counts.RESULT -or $counts.RAW -ne $replay.samples.Count -or
    $counts.PROCESSED -ne $replay.samples.Count) { throw '导出校验未通过' }
