# 2026-12-27 A 端离线复核

基线 a24e426。Windows、MSVC 19.50、Qt 6.11.0、SQLite CLI 3.51.2。使用 A 的独立验收程序调用 B 的服务，不改 B 工作区。未连接串口。所有结果仅限 SIMULATED / REPLAY。

## 构建和复现

1. 用 [固件离线入口](../../hardware/tests/verify-offline.ps1)生成两档文本和同名 JSON。先验证串口帧，再转换序号、设备微秒到毫秒偏移、原码和端点标志。两处序号不连续显式记录，第二处表示断开期间丢失的槽。JSON 没有真实串口握手和断开事件，不能验证真实连接生命周期。
2. B 项目在 tasks/B-软件/software。原样以 Qt 6.11.0 编译遇到 moc 版本不兼容。本次仅在全新临时副本用同版 moc 重新生成 14 个预生成 cpp 及 tst_ui_smoke.moc（后者使用 -i）。CMake、Ninja、Release、BUILD_TESTING=ON，运行 ctest --output-on-failure。[现有 6 组均通过](ctest.txt)。不等同于原仓库直接构建成功。
3. 在已加载 MSVC x64 环境的 PowerShell 7 中，分别将下列变量指向 Qt 根目录、临时源码副本、含静态库的 Release 目录和合成 JSON 目录。需 sqlite3 在 PATH 中。每次运行新建临时目录，不使用个人数据库。

```powershell
$opts = @{QtRoot=$qt; SourceDir=$source; BuildDir=$build; ReplayDir=$replays}
& ./acceptance/tools/run-replay.ps1 @opts -Mode stop
& ./acceptance/tools/run-replay.ps1 @opts -Mode full
```

两条命令独立执行，当前缺陷会使复测返回失败。完整模式每档约 164 秒。用 [CSV 检查脚本](../tools/check-export.ps1)的 -CsvPath 和 -ReplayPath 指向每档导出 CSV 和原 JSON。用[只读查询](../tools/audit-replay.sql)对单会话库复算。手动停止单独使用新库。

## 实际结果

默认 8 秒分析窗、5 点滑动平均，按样本更新。下限 65、上限 120、持续 1 秒、冷却 5 秒，仅用于触发合成对照。统计单位为已落库的结果行，算法并非每帧都写一行结果。

| 项目 | 50 Hz | 100 Hz |
|---|---:|---:|
| 采集原码与滤波行数，各 | 7999 | 15999 |
| 已存结果 / 有效 / 无效 | 677 / 317 / 360 | 651 / 305 / 346 |
| 有效均值 bpm | 59.807 | 59.902 |
| 恒值、全零、满量程各自完整段结果数 | 各 50 | 各 48 |
| 上述三段有效结果 / 告警 | 0 / 0 | 0 / 0 |
| 单槽漏采 / 断流缺号 | 5000 / 7000～7199 | 10000 / 14000～14399 |
| 恢复后首个有效结果末序号 | 7599 | 15199 |
| 全程告警 / 成功确认 / 重复确认被拒 | 4 / 1 / 1 | 4 / 1 / 1 |

两档均自然结束，原码、序号与输入一致，CSV 结果状态、心率和质量等级与库一致。两库使用 pulselab_db 的 backup、validate-backup、restore-backup 恢复到空目录，恢复后审计查询与恢复前相同。现有备份测试不覆盖最终交付环境。

首次离屏导出缺少字体，PDF 无可提取文本。设置 QT_QPA_FONTDIR 为 Windows Fonts 后，在恢复库重新导出同会话，时间范围覆盖完整会话。核对[50 Hz 报告](SIMULATED-50.pdf)与[100 Hz 报告](SIMULATED-100.pdf)渲染和文本，均为一页；有效数和均值对应数据库，缺口仍误报为零。报告中的“原始窗口”是库内标识，不能替代 CSV 的来源序号。

**结论：AIR-06 未通过。** 手动停止、断流残留、缺口持久化和导出问题详见[缺陷表](../defect-log.md)。尚不能据此认定界面操作、实际遮光、接触或生理测量表现。
