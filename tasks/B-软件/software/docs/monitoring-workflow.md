# 步骤 07–11 无硬件工作台与验收缺陷修复

| 项目 | 内容 |
|---|---|
| 文档编号 / 版本 | SW-MON-001 / v1.0（2026-12-28 验收缺陷修复后） |
| 依据 | `B-SW-v1.0` 步骤 07–11；`acceptance/defect-log.md` 的 SW-DEF-0001～0006；`acceptance/tools/replay_probe.cpp` 与 `check-export.ps1` |
| 范围 | 仅合成生成、合成回放、本地 SQLite、原生 Qt；不访问串口或网络 |
| 数据库 | 继续使用模式 v4（15 张 STRICT 表、17 个索引、4 个迁移），本次没有新增或修改迁移 |

## 1. 工作台流程

1. **界面 3 · 实时监测**：`MonitoringPage` 让操作者选择仍启用的受测者、模拟设备、冻结的配置版本和模拟场景/回放；`MonitoringService` 在专用 `QThread` 内用独立 SQLite 连接驱动模拟源、调用 `SignalProcessor`（`PulseLab.PPG.Reference/1.0.0`），按批次写入 `raw_samples`、`processed_samples`、`processed_results`、`alerts`、`acquisition_gaps` 并收尾 `sessions`。界面只轮询有界快照和绘制缓存，不是历史或报告的事实来源。
2. **界面 4 · 教学告警**：`AlertService` 版本化保存本地规则；只在有效心率严格越限且持续达到门槛时触发，冷却内不刷屏。告警事实不可改删，确认独立写入 `alert_acks` 并显示确认人/时间/备注。
3. **界面 5 · 历史趋势**：`HistoryService` 只从 SQLite 读取，按 UTC 半开区间与来源过滤；明细保留窗口、快照、算法与时间口径，趋势按时间桶显示均值与最小/最大，未确认/无效结果不混作有效心率，缺口不补零、不跨段连线。
4. **界面 6 · 报告导出**：`ReportService` 用 Qt 原生 `QPdfWriter`/`QPainter` 生成 PDF，用 UTF-8 BOM CSV 导出明细，同一筛选口径包含范围、来源/回放、时区、质量、告警确认和版本；文件原子落盘，成功/失败记录进入 `export_records`。

工作台仍先经过本地账号登录；所有入口都是 C++17/Qt Widgets，没有 Web 页面、WebView、Python 应用运行时或对外数据服务。

## 2. 验收缺陷修复对照

修复针对 A 在基线 `a24e426` 记录的六项缺陷。用户要求本次不新增测试用例，因此只修实现、复用原有回归并以 A 的只读输入和探针复核；下列“实测”均为修复后 2026-12-28 的结果。

| 编号 | 修复落点 | 修复后实测 |
|---|---|---|
| SW-DEF-0001 | `monitoring_service.cpp` 的收尾：来源正常完成写 `COMPLETED`；主动停止写 `INTERRUPTED`；数据源/写入致命错误写 `ABORTED`；实际成功的终态带结束时间，不再把 `STOPPED` 写入数据库。界面仍可显示“已停止”。 | 50/100 Hz 原探针 `stop`：退出 0，UI 最终 `STOPPED`，SQLite 会话 `INTERRUPTED`、结束时间非空，已有 99/196 条原始样本和 9/8 条结果可回查。两档 `full` 自然结束：退出 0、`COMPLETED`、结束时间已写。 |
| SW-DEF-0002 | `monitoring_service.cpp` 增加 500 ms 无新样本判定：调用 `processor->noteGap()` 和 `alerts.resetEpisode()`，清空当前 BPM、质量分、告警提示，状态为 `NO_DATA`/`UNKNOWN`；新批次到达只进入恢复预热，完整连续窗重新得出有效心率后才解除，不沿用旧值。 | 50/100 Hz 全回放均在模拟缺口/断流区间后恢复；探针“断流保留读数轮次”均为 0。最终有效结果为 677/651 条、告警 4/4 条，来源仍为 `SIMULATED`/回放。 |
| SW-DEF-0003 | `MonitoringService` 把每个 `SourceGap` 经 `StorageRepository::insertAcquisitionGap` 落为 `REPLAY_MISSING`（回放）或 `SEQ_GAP`（生成）；`HistoryService` 读取缺口，PDF/CSV 缺口段与数据库一致，趋势绘制不把空缺当作正常点。 | 全回放 50 Hz 缺 `5000..5000`、`7000..7199`；100 Hz 缺 `10000..10000`、`14000..14399`。每档 `acquisition_gaps=2`；CSV `GAP`、SQLite、历史汇总与 PDF 缺口段一致；原码未补造。 |
| SW-DEF-0004 | CSV 导出只写一份与表头对应的行值，不再先写 11 列再补 13 个空字段。记录类型 `RAW`/`PROCESSED`/`RESULT`/`GAP` 在首列明确输出。 | 50 Hz 数据行共 16,677 行（7999 RAW + 7999 PROCESSED + 677 RESULT + 2 GAP）；100 Hz 共 32,651 行（15999 + 15999 + 651 + 2）。两档均按表头解析为 43 列，行宽异常 0，由 `check-export.ps1` 实读通过。 |
| SW-DEF-0005 | `monitoring_analytics.cpp` 的 RESULT 查询连接原始窗口、设备编号/版本与会话快照，CSV 表头增至 43 列，导出设备号、采集/接收/处理时间、结果窗口起止序号/样本ID/采集时间、快照ID/版本、算法版本、固件/协议版本。PDF 版本节同样区分采集回放设备与窗口版本。 | 以 A 的 `SIM-AIR006`、`AIR-06` 回放核对：RAW/PROCESSED 的序号和 ADC 与原 JSON 逐项一致；有效 RESULT 的 `source_seq` 窗口首末与结果计算窗一致，并输出 `SIM-AIR006`、采集时间 `sampled_at_utc_ms`、接收时间 `received_at_utc_ms`、处理时间 `computed_at_utc_ms`、快照 `1/v1`、算法版本。固件/协议没有真实值，统一输出“未提供（SIMULATED 模拟数据）”，不伪造版本。 |
| SW-DEF-0006 | CSV/Pdf 查询与格式器区分 `std::optional`/SQL NULL：没有确认记录时确认人、确认时间、备注均为空；只有真实确认行才输出确认人和时间。无效结果不给 BPM。 | 全回放每档只有 1 条真实确认；无确认人却有确认时间的行数为 0，无告警/未确认结果的确认时间列为空，无效结果未写数值 BPM。 |

另外修正了两处验收时暴露的导出/显示问题：

- PDF 的版本节原先把缺口按快照 0 分组，产生错误的“配置快照 #0”重复块。`HistoryGap` 现在携带缺口所属会话的 `configSnapshotId`，版本节只展示真实存在的快照和版本，不再出现 `#0`。
- 原生界面补全 QSS 的白底输入控件、下拉框、数值框、表格和表头样式；界面 3–6 由真实操作填充演示截图，告警表列宽/文字不再被裁切，历史趋势的 Y 轴忽略无效/空桶的 `0` 值，不再把数值范围算成负数。`docs/previews/03-monitoring.png`～`06-report.png` 已重新生成并目检。

## 3. 修复后验证记录

- **回归**：`scripts\test.cmd`（实际为 `scripts\pulselab.ps1 test`）在 Release 下重新构建并运行现有六套 CTest：`pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_acquisition`、`pulse_processing`、`pulse_storage`，**6/6 通过，0 失败**；总计约 47.61 秒。没有新增测试方法或测试文件，`tst_*` 源码未改。既有测试不是步骤 07–10 的替代品，本次验收修复由下列原探针/导出件核对补足。
- **复用 A 的回放输入**：只在 `build/acceptance-air06-proof` 的隔离目录内重新编译并运行 A 的 `replay_probe.cpp`，读取 `SIMULATED-AIR-06-50.json` 与 `-100.json`，未改 A 的 acceptance 文件。两档 `full` 均退出 0、最终 `COMPLETED`、原码与滤波均与回放同量、缺口 2、告警 4、断流保留旧读数 0 轮；50 Hz 原码/滤波各 7999、结果 677；100 Hz 原码/滤波各 15999、结果 651。`stop` 两档终态与留存记录见上表。
- **CSV/SQLite 对账**：按记录类型逐项核对 RAW、PROCESSED、RESULT、GAP；确认 `sampled_at` 是回放基准时刻加样本偏移、`received_at`/`computed_at` 为本次实际运行时刻；无效结果数值列为空；确认行有确认人且为真实 2026-12-28 时间。GAP 的两个区间与 SQLite 一致，`after_sample_id`、下一真实样本时间均与原始窗口匹配，没有补零或把空缺写成正常采样。检查用的核对脚本属于一次性证据整理，没有写入软件或新增软件测试。
- **PDF**：对两档实际导出 PDF 提取文本并归一化后检查六个段标题、缺口数量/具体序号、固件/协议“未提供（SIMULATED 模拟数据）”、算法版本、来源标识、窗口版本 `v1` 和非诊断声明；`配置快照#0`、`1970-01-01`、重复版本块均不存在。
- **真实控件截图**：`scripts\capture.cmd`（`scripts\pulselab.ps1 capture`）退出码 0；隔离临时库内驱动真实登录、目录、合成源、规则/告警、历史查询、PDF/CSV 导出，重生成 `00-login.png`～`09-account-phone.png`。`03-monitoring.png` 实拍 SIMULATED 合成快速心率 112 bpm、GOOD/89%、原始/滤波/结果累计、低值提示；`04-alerts.png` 实拍规则 v1、告警记录与确认按钮；`05-history.png` 实拍有效/无效计数、趋势与明细；`06-report.png` 实拍导出成功提示与最近两条真实文件。截图是捕获脚本临时演示数据，不随应用预置，不是医疗实测。
- **审计记录**：`build/acceptance-air06-proof/audit-summary.txt` 记录了两档回放/导出的对账摘要；该目录是本地构建验证输出，不属于交付版本控制内容。

## 4. 边界

- 本步骤仍只消费合成/回放数据，真实串口、ESP32、真实校准与板卡联调没有实现，也没有把合成结果标为真实测量。
- 手机号绑定仍是本地资料（无短信验证），见[认证与账户设置](authentication.md)。
- 现有六套回归中步骤 07–10 的覆盖仍有限；本次没有按用户要求新增测试用例，而用 A 的原探针、原回放文件、导出核对和真实控件渲染作为验收修复证据。后续增补测试须另行取得要求。
