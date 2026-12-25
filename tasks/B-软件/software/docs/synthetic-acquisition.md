# 配置、模拟数据源与合成回放（步骤 05）

| 项目 | 内容 |
|---|---|
| 文档编号 / 版本 | SW-ACQ-001 / v1.0 |
| 日期 | 2026-12-25 |
| 对应任务 | B-SW-v0.8 · 步骤 05：配置模型、模拟数据源、合成回放、界面 2 |
| 技术边界 | C++17 + Qt 6.8 Widgets，纯本机；不启动网络/Web 服务、不访问串口或真实设备 |
| 当前结论 | **步骤 05 已实现并通过 Release 自动测试、原生界面实拍与隔离启动烟测；后续步骤尚未实现** |

本文件记录步骤 05 的实际产物与验证口径。配置与模拟原始数据用于无硬件阶段的软件联调，**不是实测波形、不带 mV 单位、不输出正式心率或诊断结论**。数据库模式没有新增迁移：本步复用 v4 的不可变 `config_snapshots`；模拟会话与原始批次只保留在当前进程内，未写入 `sessions` / `raw_samples`。

![使用中的界面 2：模拟生成源、固化 v1 与原始 ADC 曲线](previews/02-connection-calibration.png)

## 1. 操作入口与页面结果

启动 `PulseLab`，以管理员或普通用户登录，打开左侧 **连接与校准**（界面 2）。该页现在是无硬件模拟工作区，不再只是静态预览；原“步骤 02 · 界面预览”角标已换为 **“步骤 05 · 模拟采集”**。

1. **检查或编辑配置。** 选择采样率、滤波方法及窗口、心率计算窗口、心率上下限；修改控件只标记“未保存”，不会偷偷入库。点 **保存为新版本** 才追加不可变快照；点 **恢复默认值** 只恢复界面为默认值，需再保存才形成版本。首次空库**不会自动写快照**：页面显示默认控件并提示“尚无已保存快照”，开始采集前需先点保存，形成 v1。以后重启读最新快照，旧版本保留而不是覆盖。
2. **开始合成生成会话。** 数据来源选“实时模拟生成”，选六种场景之一、设置非负整数种子，按 **开始采集**。开始前重新读取最新配置并冻结为本次内存快照；曲线区显示 **RAW ADC · SIMULATED** 原始整数、来源、场景和固件化版本。计时器按采得时刻分批交付；采集中显示累计原始样本、实际采样率、报告缺段数、会话冻结版本。
3. **暂停/继续/停止。** **暂停** 保留当前数据，按钮切换为继续；暂停期间不产生新样本，继续累加从暂停点之后的逻辑采样时间；停止结束当前会话，之后可重新开始。重复/不适用的动作被界面按钮状态阻断，状态栏与提示文字同步更新。
4. **合成回放。** 数据来源改选“合成回放”，选择内置样例或自己的 JSON 文件；回放采样率必须等于当前保存的模拟配置采样率，否则提示不启动。回放严格按样例中的偏移给出批次和缺口，页首仍明确标 **SIMULATED · 仅合成**，来源说明含 **REPLAY**，不冒充实测。
5. **运行中保存新版本。** 采集中仍可保存一个新快照供以后使用；当前会话继续使用开始时的冻结版本与速率，不切源、不重释已显示样本。页面状态和子标题分别显示“最新已存 vN”与“会话固化 vM”，底部提示下一次开始才采用新版本。停止后用新快照可开始新会话。
6. **真实硬件仍不可用。** 页面明确显示 **“真实串口与硬件校准：待 A 协议与校准文档，尚未实现”**；下拉只有模拟生成/合成回放两种，没有伪“已连接/已校准”，也不调用串口 API。显示“只读：已登记模拟设备 N 台”只说明来自步骤 04 本机目录，不把其当作真实设备在线。

页面源码：`src/ui/pages/connection_page.h/.cpp`；`MainWindow` 与 `ApplicationController` 接受可选的 `AcquisitionService*`，`main.cpp` 在打开同一个本地库后创建服务并注入；未接服务的旧预览/冒烟构造仍可显示。`preview_capture` 用隔离演示库启动页面后自动开生成会话，所以实拍是运行中的真实控件，不是贴图。无新 `Q_OBJECT` 类，沿用 `pulselab_ui` 的手工 MOC 流程。

## 2. 配置模型、范围与规范化

模型位于 `src/domain/acquisition_config.h/.cpp`（`pulselab_domain`），所有限制经 `validateAcquisitionConfig` 返回可读中文错误：

| 设置 | 默认值 | 步骤 05 接受范围 / 规则 | 存储 |
|---|---:|---|---|
| 采样率 | 100 Hz | 整数 25–250 Hz | `sampling_rate_hz` |
| 滤波方法 | 移动平均 | `NONE`、`MOVING_AVERAGE`、`MOVING_MEDIAN` | `filter_method` |
| 滤波窗口 | 5 个采样点 | 平均/中值为 3–51 的奇数；`NONE` 必须为 1 | `filter_params_json.window_samples` |
| 心率计算窗口 | 8000 ms | 4000–30000 ms 的整数 | `hr_window_ms` |
| 心率下限 | 50 bpm | 30–240 bpm，且上限至少高于下限 20 bpm | `hr_params_json.min_bpm` |
| 心率上限 | 180 bpm | 30–240 bpm，且高于下限至少 20 bpm | `hr_params_json.max_bpm` |

范围是步骤 05 的模拟/业务配置契约，**不是 A 的硬件能力表，也不是医学正常范围**。`filterParamsJson` 对 `NONE` 写 `{"window_samples":1}`，其余写实际奇数；`heartRateParamsJson` 写 `min_bpm`、`max_bpm`。反向读取 `configFromStoredParts` 要求两个参数都是 JSON 对象、只含上述已知键、为整数且在范围中，任何未知键/类型错误/越界都拒绝，避免数据库只做“任意 JSON”而使旧版本含义漂移。当前尚未执行任何滤波或心率算法；候选配置的算法实现和真实可用范围由步骤 06 决定，届时不能静默改变本步已存快照的解释。

## 3. 不可变快照与失败回滚

- `AcquisitionService` 构造需要已打开的 `storage::Database&`；`saveConfig(config, createdAtUtcMs, note)` 先校验模型和填充规范化参数，再调用 `StorageRepository::insertNextConfigSnapshot`。仓储在**单个即时事务**内取当前 `MAX(version_no)+1` 并插入，成功后提交；无效或在数据库插入时报错则回滚。事务外不再嵌套第二个 `beginImmediate`（早期预览失败“已有活动事务”已修复），空库首份版本为 1，失败不占号。
- 配置表的禁 `UPDATE`/禁 `DELETE` 触发器仍在数据库层生效：旧快照不可改删，已显示/已存版本总是原解释。版本只能追加；页面显示的快照时间为 UTC 保存时间（界面为本地时间）。
- `latestConfig(&error)` / `latestSnapshot(&error)` 按最大版本读取并重新解析规范化 JSON。关闭并重开同一位置数据库后仍恢复最新版本及所有旧快照；`AcquisitionService::freeze(loaded, &error)` 再做一次验证并复制值，得到会话独占的 `FrozenAcquisitionConfig{snapshotId,versionNo,createdAtUtcMs,config}`。
- `ConnectionPage` 在开始会话时读取最新并冻结；保存新版本只更新“最新已存”显示，当前 `m_frozen` 与会话监视值保持不变。步骤 05 不把这些内存快照/批次写入 `sessions`/`raw_samples`/处理结果；步骤 07 才实现持久化、事务关停与旧结果回查。

## 4. 统一数据源、生成与合成回放

`src/datasource/data_source.h` 的 `DataSource` 是 Qt 原生抽象基类，向步骤 07 的真实适配器保留同一契约：`origin()`、`inputMode()`、`sourceLabel()`、`isSynthetic()`、`state()`、`start()`、`pause()`、`resume()`、`stop()`；信号为 `batchGenerated(DataBatch)`、`stateChanged(SourceState,QString)`、`sourceError(QString)`。状态枚举为 `Stopped / Running / Paused / Finished / Error`。

`SourceSample{sourceSeq,sampledAtUtcMs,rawAdc,deviceStatus}` 和 `SourceGap{missingFromSeq,missingToSeq,startedAtUtcMs,endedAtUtcMs}` 只表达原始事实。`DataBatch{origin,inputMode,sourceLabel,scenarioKey,synthetic,samplingRateHz,batchIndex,samples,gaps}` 明确标来源；步骤 05 的原始值都是 **0–4095 的 ADC 整数**，不是电压或缺数值。`ConnectionPage` 只接受 `synthetic==true` 且 `origin=="SIMULATED"` 的批次用于其监视区；缺失区间作为独立 `SourceGap` 事件与断线标记显示，不补造样本。

### 4.1 固定种子模拟生成

`SimulatedDataSource(options)` 是 `pulselab_datasource` 的确定性生成器：`SimulationOptions{samplingRateHz,seed,scenario,startUtcMs}`，默认种子 `20261225`、正常静息。输出由种子、样本序号和通道的确定性混合计算，不依赖系统随机数或墙钟，因此**同配置、同种子、同情境重放生成值可重复**。采样时间是逻辑时间 `startUtcMs + seq * 1000 / rate`；`QTimer` 以 10 ms PreciseTimer 触发并按累积活动纳秒计量应交付样本数，`rate` 同时决定生成步长与实际交付速率，而非仅显示标签。暂停不计活动时间；恢复继续序号；不重复/跳过正常样本。源直接在 GUI 线程运行，属于本步轻量模拟；高负载下的丢弃/积压、采集线程与持久化不在本步声称完成。

| 场景键 | 界面名称 | 合成目的（不是临床表现或诊断） |
|---|---|---|
| `NORMAL_REST` | 正常脉搏 · 静息 | 规则脉搏波形，参数基准约 72 bpm |
| `NORMAL_FAST` | 不同心率 · 较快 | 更高频的规则合成波形，用来区分速率/HR 配置 |
| `POOR_CONTACT` | 接触不良 | 低幅波形叠加接触变化/漂移，用于鲁棒性调试 |
| `NOISY` | 高噪声 | 波形叠加较强噪声，用于后续处理质量评估 |
| `NO_SIGNAL` | 无信号 | 接近恒定基线的低幅底噪，不冒充有效脉搏 |
| `DROPOUTS` | 波形缺段 | 规则生成中周期性报告采样缺口，检验不插值/缺口显示 |

实现不是从真实传感器采样，也不应据场景名称给出医学/质量等级结论；这些留给步骤 06 的算法和质量门槛。

### 4.2 合成回放 JSON 与内置样例

`ReplaySource::fromFile` / `fromJson` 仅接受**合成回放**：顶层 `format="pulselab.synthetic-replay"`、`formatVersion=1`、`origin="SIMULATED"`、`synthetic=true`、整数 `sampling_rate_hz` 25–250、非空 `scenario`（≤48 字符）、`display_name`（可省）、非空 `samples`（最多 1,000,000）及可选 `gaps`。每个样本必须为对象并含整数 `seq`（≥0、严格递增唯一）、`offset_ms`（≥0、严格递增）、`raw_adc`（0–4095 整数非浮点）、非空 `device_status`。`gaps` 每项含 `missing_from_seq`、`missing_to_seq`、`start_offset_ms`、`end_offset_ms`，序号/偏移范围合法且不重叠已存在样本。文件必须可完整读取且不超过 32 MB；坏 JSON、错误版本、`REAL`、`synthetic=false`、违约率、浮点/越界 raw、无序序号/偏移或缺字段都拒绝并给中文原因。

回放输出固定 `origin=SIMULATED`、`inputMode=REPLAY`、`synthetic=true`，保留样例中原始整数值、序号、相对时间与缺口，不会改标成实测。回放按相对 `offset_ms` 的时序推进，保留文件所录节律（不重新按均匀采样率造波）；页面还会检查回放声明速率与开始会话冻结的配置速率一致。暂停保持当前位置，继续后按偏移顺序完成，终态为 `Finished`。

内置资源由 `resources/resources.qrc` 的 `/replays` 前缀打包，`src/datasource/replay_source.cpp` 也可读任意外部合法文件：

| 内置样例 | 采样率 / 长度 | 用途 |
|---|---|---|
| `resources/replays/synthetic_rest_100hz.plr.json` | 100 Hz，500 样本，0–4990 ms，无缺口 | 与默认 100 Hz 配置相配的稳定合成静息回放 |
| `resources/replays/synthetic_irregular_50hz.plr.json` | 50 Hz，192 样本，0–3980 ms，含 1 个缺口 | 需把保存的模拟配置设为 50 Hz 后回放；演示保留原始缺口 |

样例是确定性合成数据，不宣称其代表任何真实个体的测量。

## 5. 自动验证与实跑证据

以下为**步骤 05 验收时点**的 Release 构建与 `scripts\test.cmd`、`scripts\capture.cmd` 实际记录（2026-12-25）；后续步骤 06 新增 `tst_processing`，最新六套回归见[信号处理验收](signal-processing.md)与 [README](../README.md)：

- `tst_acquisition` 源码位于 `tests/tst_acquisition.h/.cpp`，使用 `pulselab_domain`、`pulselab_datasource`、`pulselab_services`、`pulselab_storage`、`pulselab_ui` 的真实实现，在隔离临时库/目录运行。**Qt Test 报告 8 passed**（包括 `initTestCase`/`cleanupTestCase`；6 个业务测试方法）：配置校验与存储往返；快照版本/重开/不可变/插入故障回滚；六场景固定种子确定性；速率与缺段；回放拒绝错标/坏数据与暂停恢复；连接页配置、快照冻结、生成/回放操作。失败用例曾实际被捕获并修复，未删除断言规避。
- 快照用例覆盖：空库→v1→v2，非法配置不写库，临时数据库 `BEFORE INSERT` 触发器注入故障让 v3 的候选插入在事务内失败：应报“配置快照写入失败”、事务回滚、最新仍 v2；移除注入后下一份成功版本是 v3，不留下版本空洞。另验证 v2 重开后 v1/v2 原值仍在，表级改/删被拒。页面用例独立验证从 v1 至 v4：保存、恢复默认/保存、采集中保存新版本，旧冻结副本与运行速率不变。
- **CTest 5/5 通过**：`pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_acquisition`、`pulse_storage`。步骤 05 新测试未在首次交付前注册的遗漏已修复：`CMakeLists.txt`、`scripts\pulselab.ps1 test` 都加入 `tst_acquisition`，`scripts\test.cmd` 实际输出该套结果。回归未放宽旧断言。
- `scripts\capture.cmd` 重新生成 `docs/previews/02-connection-calibration.png`：截图为实际 `ConnectionPage`，显示运行中合成波形、RAW ADC/SIMULATED、已保存 v1/固化 v1、速率 100 Hz 与真实累计样本；另有旧页与登录/设置页预览。未把效果图当运行证据。
- 实际 `scripts\build.cmd` 生成 Release `PulseLab.exe`；用隔离 `PULSELAB_DATA_DIR` 启动真正 main 存活 3 秒后关闭，检查到 `pulse_ui_smoke` 等旧测试通过及数据库 schema v4、WAL、迁移 4 行、业务表空。启动烟测仅验证入口/数据库打开，**不代表真实串口/采样/校准**，也不以 offscreen 截图替代。此前旧进程占用 DLL 的构建失败通过正常关闭旧窗口解决。

复跑（在 `tasks\B-软件\software`）：

```powershell
.\scripts\configure.cmd
.\scripts\build.cmd
.\scripts\test.cmd
.\scripts\capture.cmd
```

## 6. 完成边界与后续接口

- **已完成**：范围/默认/校验的配置模型，保存/读取/恢复默认界面，不可变版本与失败回滚，启动冻结副本且运行中保存不重释当前会话；统一数据源接口、固定种子原始 ADC 整数源和六场景、可验证合成回放、内置样例、原生 Qt 界面 2、明确 SIMULATED 标识及真实硬件待办说明；自动测试与实拍/烟测记录。
- **未完成**：滤波/心率实际计算、质量评估、处理结果持久化、采集工作线程与有界队列/背压、自动异常恢复、UI 的会话历史、真实 ADC/串口、硬件校准、设备协议。不会用本步的合成波形、内存冻结副本或预览数量冒充步骤 06/07/12 的持久业务结果或真实测量。
- 给后续步骤的接口：`DataSource` 抽象可接真实适配器（真实来源与合成来源必须继续严格区分），`FrozenAcquisitionConfig` 绑定版本及规范化参数；`config_snapshots`/`sessions` 已有外键模型供步骤 07 使用。真实串口/帧格式/引脚/校准条件仍只在 A 的文档确认后于步骤 12 接入，届时本页的模拟入口和只读目录不删除。
