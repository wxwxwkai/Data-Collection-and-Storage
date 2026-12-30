# 数据字典（当前 SQLite 模式 v6；含 v4 历史基线）

| 项目 | 内容 |
|---|---|
| 文档编号 / 版本 | SW-DATA-001 / v2.0（当前模式 v6：账号与个人档案关联、身高体重/BMI 字段；含 v4 历史基线） |
| 日期 | 2026-12-30（首版 2026-12-24；v1.4 为 2026-12-25；v1.5 为 2026-12-28） |
| 依据 | B-SW-v1.0、[架构设计](architecture.md)、[步骤07–11工作流与验收修复](monitoring-workflow.md)、[配置、模拟数据源与合成回放](synthetic-acquisition.md)、[本地账号注册、登录与账户设置](authentication.md)、[受测者与设备目录](subject-device-directory.md)、[存储层实现说明](storage.md)、课程任务书 |
| 状态 | **当前模式版本 6：18 张 `STRICT` 表、19 个显式索引、6 个内嵌迁移。** 当前 Release 构建通过，七套 CTest 7/7、Qt Test 61 passed；新增个人档案/BMI 与管理员删除普通账号自动测试实际通过。SQLite 3.49.1；详见[个人档案、BMI 与账号管理验收](account-health-profiles.md) |

可执行依据为 [`db/0001_initial_schema.sql`](../db/0001_initial_schema.sql) 至 [`db/0006_account_subject_health.sql`](../db/0006_account_subject_health.sql) 六个按序追加迁移；若说明与 DDL 有疑义以已测试的 DDL/触发器为准并应修订文档。后续模式变更必须追加新迁移，不修改已应用脚本或删库掩盖升级。

## 0. 当前 v6 增补（优先于下文 v4 历史基线）

- **v5（`0005_board_measurements.sql`）**：`board_measurements(session_id INTEGER PRIMARY KEY REFERENCES sessions(id), calibration_id INTEGER NOT NULL UNIQUE REFERENCES calibration_records(id), port TEXT NOT NULL, active_ms INTEGER)` 保存实板会话扩展；`board_events(id INTEGER PRIMARY KEY, session_id INTEGER NOT NULL REFERENCES sessions(id), stamp INTEGER NOT NULL, category TEXT NOT NULL, detail TEXT NOT NULL, confirmed_at INTEGER, confirmed_by TEXT)` 保存板卡事件，并有 `idx_board_events_time(stamp,session_id)`；`subject_notes(subject_id INTEGER PRIMARY KEY REFERENCES subjects(id), age INTEGER CHECK(age BETWEEN 1 AND 130), gender TEXT, note TEXT)` 保存教学档案可编辑的个人备注。实际业务服务还校验年龄 `0–130`（0 表示未填）、性别选项及备注长度，数据库 `age` 最小为 1，写入时把未填年龄映射为 `NULL`。
- **v6（`0006_account_subject_health.sql`）**：`app_users.subject_id INTEGER REFERENCES subjects(id) ON DELETE SET NULL CHECK(subject_id IS NULL OR subject_id > 0)`，以唯一部分索引 `idx_app_users_subject_id ON app_users(subject_id) WHERE subject_id IS NOT NULL` 强制每个普通账号至多关联一份档案；`subjects.account_owned INTEGER NOT NULL DEFAULT 0 CHECK(account_owned IN (0,1))` 区分账号自建档案；`subject_notes.height_cm REAL CHECK(height_cm IS NULL OR (height_cm BETWEEN 80.0 AND 250.0))`、`weight_kg REAL CHECK(weight_kg IS NULL OR (weight_kg BETWEEN 20.0 AND 300.0))` 保存可选健康参考值。服务只接受身高体重同时为空或同时填写，业务校验范围与数据库 CHECK 一致 80–250 cm / 20–300 kg；BMI 是派生展示值，不另存，避免与身高体重不一致。
- **旧库回填**：升级 v6 时给尚未关联的旧 `role='USER'` 账号各建一份 `account_owned=1` 的活跃受测者档案；优先别名 `用户%06d`，如与历史手工档案冲突则递归选择首个未占用的 `-<n>` 后缀，再回填 `app_users.subject_id`。不错误复用同名历史档案，不改管理员档案。v5→v6 追加前会 `VACUUM INTO` 一致性备份 `before-account-health-v6-*`，失败则事务回滚并保留旧库；v4→v5 的旧备份路径保留。**以下第 1 节起为 v4 当时逐项字段说明，未逐表重写；v2–v6 的新增与当前设计以本节、实际迁移及验收文档为准。**

## 1. 通用约定

- 单个本地 SQLite 业务库；表名和列名用 `snake_case`，时间列以 `_utc_ms` 结尾。
- 绝对时间保存为 **UTC Unix 毫秒整数**（SQLite `INTEGER`，64 位），不是本地时间文本。显示时区由界面/导出记录保存。
- 主键为 `INTEGER PRIMARY KEY`（rowid 别名）。布尔值用 `INTEGER` 且 `CHECK (col IN (0,1))`。
- SQLite `TEXT` 存 UTF-8 文本；`REAL` 存浮点结果；原始 ADC 永远是 `INTEGER`，不得存为带单位的 REAL 文本。
- 每个连接执行 `PRAGMA foreign_keys = ON`；外键违规必须报错。业务事实不级联删除：受测者、设备、配置、规则通过停用/追加新版本维护，测量、处理、告警和确认受 `RESTRICT` 保护。
- 实际建表均带 `STRICT`，类型域由严格表与 `typeof`/`CHECK` 一起保证。`CHECK`、唯一和外键之外，跨越行的身份/血缘/方向约束由本模式中的 `BEFORE INSERT/UPDATE/DELETE` 触发器落成；具体名称和行为见 [存储层实现说明](storage.md)。
- 本机 Qt SQLite 3.49.1 已验证支持 JSON 函数：配置参数、心率参数、校准参数和导出筛选列均以 `json_valid(...)` 与 `json_type(...)='object'` 强制为 UTF-8 JSON 对象。键名、取值范围和算法/规则含义仍由后续服务校验。
- 所有业务外键为 `ON UPDATE RESTRICT ON DELETE RESTRICT`。`subjects/devices` 通过停用保留历史，原始样本、处理结果、告警和确认等事实表禁止改删；各表不可变性以实际触发器为准。
- 所有状态枚举以本文件的英文代码为准；中文只是展示文字，不写入数据库做比较。

### 1.1 来源、模式和等级枚举

| 枚举 | 允许值 | 含义 |
|---|---|---|
| `origin` | `SIMULATED` / `REAL` | 合成数据 / 真实来源数据；不是界面主题或文件名决定 |
| `input_mode` | `LIVE` / `REPLAY` | 实时生成或真实采集 / 回放既有数据；回放必须有“回放”标识 |
| 会话状态 | `RUNNING` / `COMPLETED` / `ABORTED` / `INTERRUPTED` | 运行中 / 正常结束 / 启动或写入等失败中止 / 来源中断或异常退出后识别 |
| 结果状态 | `OK` / `INVALID` | 当前持久化的有效窗口结果 / 无效窗口结果；“预热、计算中”是未落结果的运行态 |
| 质量等级 | `GOOD` / `FAIR` / `POOR` / `INVALID` | 仅表示本软件算法的信号质量分档；算法和分档阈值在步骤 06 固定并测试，不是医学分级 |
| 告警类型 | `LOW_BPM` / `HIGH_BPM` | 教学阈值事件：低于/高于设定值；不得显示成诊断名称 |

界面上的“未知、未连接、已连接、已校准”等不靠设备表的默认布尔值生成。真实设备的连接或校准没有 A 冻结定义/真实记录时只能是“未知”；合成运行态也必须标为模拟。

## 2. 表间关系

```text
subjects 1 ─── N sessions N ─── 1 devices
                         │
                         ├── N raw_samples 1 ── 0..1 processed_samples
                         │       └──────────────< processed_results（引用窗口起止样本）
                         ├── N acquisition_gaps（引用之前的样本，可为空）
                         ├── N alerts ── 0..1 alert_acks
                         │      └── N ── 1 processed_results
                         └── N processed_results ── N..1 config_snapshots

devices 1 ─── N calibration_records（仅真实设备，步骤 12）
alert_rules 1 ─── N alerts
export_records 独立保存一次导出的筛选、时区和结果状态
```

`config_snapshots` 同时被会话、逐样本滤波结果和窗口结果引用；同一会话内这些外键都应指向该会话冻结的同一快照。

## 3. 基础与管理表

### 3.1 `schema_migrations`（迁移记录，基础设施）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `version` | INTEGER | 非空 | 主键，`CHECK (version >= 1)`，递增模式版本 |
| `name` | TEXT | 非空 | 迁移名称，`UNIQUE` |
| `checksum` | TEXT | 非空 | 规范化内嵌迁移 SQL（统一 LF、去首尾空白）的 SHA-256 十六进制文本，打开/校验时与构建目录核对 |
| `applied_at_utc_ms` | INTEGER | 非空 | 实际应用时间（UTC 毫秒） |

### 3.2 `subjects`（受测者，只存教学假名）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 内部稳定标识 |
| `alias` | TEXT | 非空 | 教师分配的教学假名；必须等于 `trim(alias)` 且长度 1–32，实际为 `COLLATE NOCASE UNIQUE`（仅大小写不同视为重复） |
| `is_active` | INTEGER | 非空，默认 1 | `CHECK IN (0,1)`；停用不从历史删除，不能再用于新会话 |
| `created_at_utc_ms` | INTEGER | 非空 | 创建时间 |
| `updated_at_utc_ms` | INTEGER | 非空 | 最后修改，`>= created_at_utc_ms` |

不设真实姓名、身份证号、病历号、人脸、联系方式、地址等字段，也不设备注列。**实际模式 v4** 的 `trg_subjects_update_guard` 只允许改 `alias`/`is_active`/`updated_at_utc_ms`，并禁止删除记录；时间列均须非负且更新时间不早于创建时间。步骤 04 的 `SubjectDeviceService` 在写入前做界面/业务校验（空白、控制字符、Unicode 码点长度、重复教学假名），数据库的 `CHECK`/`UNIQUE` 仍是最终约束；改名不更换主键，历史会话关联保持不变。

### 3.3 `devices`（教学设备登记）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 内部稳定标识 |
| `device_code` | TEXT | 非空 | 设备/教学编号，必须等于 `trim` 且长度 4–64，`UNIQUE`；`SIMULATED` 必须以 `SIM-` 开头且仍有非空后缀，`REAL` 不得使用 `SIM-` 前缀；**登记后不可改号**，历史通过会话关联原编号 |
| `display_name` | TEXT | 非空 | 教学显示名，等于 `trim` 且长度 1–64；不使用真实受测者身份 |
| `origin` | TEXT | 非空 | 设备来源，`CHECK IN ('SIMULATED','REAL')`；创建后不变，`sessions.origin` 必须等于所选设备的来源（插入触发器） |
| `is_active` | INTEGER | 非空，默认 1 | `CHECK IN (0,1)`；停用保留历史 |
| `created_at_utc_ms` | INTEGER | 非空 | 登记时间 |
| `updated_at_utc_ms` | INTEGER | 非空 | 最后修改，`>= created_at_utc_ms` |

触发器还禁止改 `id`/`device_code`/`origin`/`created_at_utc_ms` 和删除设备；`display_name`、`is_active`、`updated_at_utc_ms` 可更新。此表**不存**易失的 `online`、`calibrated` 布尔值，也不存伪造的传感器型号/固件。最近样本来自真实库记录；连接状态来自当前会话；校准只认步骤 12 的真实记录及有效性规则。设备编号更细的硬件格式仍待 A 确认，真实在线/已校准不得写死。

### 3.4 `config_snapshots`（不可变配置版本）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 配置快照标识；被事实引用后禁改禁删 |
| `version_no` | INTEGER | 非空 | `UNIQUE`，`CHECK (version_no >= 1)`，递增显示版本 |
| `created_at_utc_ms` | INTEGER | 非空 | 保存版本时间 |
| `sampling_rate_hz` | INTEGER | 非空 | `CHECK > 0`；步骤 05 服务/业务模型只允许整数 25–250 Hz（默认 100 Hz）用于合成源，不代表真实硬件能力 |
| `filter_method` | TEXT | 非空 | 步骤 05 允许注册键 `NONE`（无滤波）、`MOVING_AVERAGE`（移动平均，默认）、`MOVING_MEDIAN`（移动中值）；只保存配置，尚未执行滤波，真实数据支持范围待步骤 06 定型 |
| `filter_params_json` | TEXT | 非空 | 数据库强制 JSON 对象；步骤 05 只写 `window_samples`：`NONE` 固定 1，平均/中值窗口为 3–51 的奇数（默认 5）；服务拒绝未知键、非整数和越界，算法执行与质量评估在步骤 06 |
| `hr_window_ms` | INTEGER | 非空 | 心率估计窗口时长，数据库 `CHECK > 0`；步骤 05 模型允许 4000–30000 ms（默认 8000 ms）；尚未计算心率 |
| `hr_params_json` | TEXT | 非空 | 数据库强制 JSON 对象；步骤 05 只写 `min_bpm`/`max_bpm`（各 30–240、上限至少高于下限 20，默认 50/180）；服务拒绝未知键/越界，**这些是配置边界而非已产生心率结果** |
| `note` | TEXT | 可空 | 教学版本备注，不含可识别个人信息 |

配置只追加新版本；实际触发器 `trg_config_snapshots_no_update/no_delete` 对整表禁改删。`version_no` 正且唯一，`sampling_rate_hz`/`hr_window_ms` 正，方法非空白。步骤 05 的 `AcquisitionService::saveConfig` 将业务校验后的配置在单个即时事务中交给 `StorageRepository::insertNextConfigSnapshot`，`version_no` 取当前最大值 +1 后插入，失败回滚且不占号；重开读取最大版本。模拟会话启动把已存快照复制为内存冻结副本，运行中可保存新版本，但只供下次新会话使用，不重释当前会话。步骤 05 不插入 `sessions`/`raw_samples`；后续步骤 07 才把会话与处理结果的 `config_snapshot_id` 持久绑定，步骤 06 需固定实际算法支持集合与版本。

### 3.5 `alert_rules`（版本化的教学告警规则）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 规则版本行标识，禁改禁删 |
| `version_no` | INTEGER | 非空 | `UNIQUE`，`CHECK >= 1` |
| `created_at_utc_ms` | INTEGER | 非空 | 版本创建时间 |
| `lower_bpm` | REAL | 非空 | 低值阈值；`> 0` |
| `upper_bpm` | REAL | 非空 | 高值阈值；`> lower_bpm` |
| `min_duration_ms` | INTEGER | 非空 | 连续/持续条件的时长，`CHECK >= 0`；语义在步骤 08 固定 |
| `cooldown_ms` | INTEGER | 非空 | 同一事件冷却，`CHECK >= 0`；避免同一段越界重复触发 |
| `enabled` | INTEGER | 非空 | `CHECK IN (0,1)`；不可改旧行，变更即新增版本 |
| `note` | TEXT | 可空 | 教学说明 |

不在此预置所谓“正常范围”、诊断阈值或医学建议。`alert_rules` 实际对改删全部拒绝，只能追加；`version_no` 正且唯一、`enabled` 仅 0/1。规则采用只追加版本链：`version_no` 最大的行是当前有效规则版本（其 `enabled=0` 时停止新告警），旧版本只用于解释/查询历史，不并行评估。步骤 08 必须记录团队/教师确认的默认规则和持续时间/冷却逻辑并在服务/触发评估中实现；在新规则尚未确认前，可启用的规则集为空，界面显示“尚未配置教学阈值”，不能自行生成告警。

## 4. 会话与采集事实

### 4.1 `sessions`（一次采集或回放会话）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 会话标识 |
| `subject_id` | INTEGER | 非空 | 外键 → `subjects.id`，`ON DELETE RESTRICT` |
| `device_id` | INTEGER | 非空 | 外键 → `devices.id`，`ON DELETE RESTRICT`；其来源应与会话一致 |
| `origin` | TEXT | 非空 | `SIMULATED` / `REAL`，创建后不变 |
| `input_mode` | TEXT | 非空 | `LIVE` / `REPLAY`，创建后不变 |
| `config_snapshot_id` | INTEGER | 非空 | 外键 → `config_snapshots.id`，该会话冻结的配置；运行中不改 |
| `algorithm_version` | TEXT | 非空 | 处理算法注册版本；不得为“unknown”或默认为最新来冒充旧结果 |
| `app_version` | TEXT | 非空 | 本软件版本，供追溯 |
| `protocol_version` | TEXT | 可空 | 真实来源按 A 文档记录；合成可为空，不填假协议号 |
| `firmware_version` | TEXT | 可空 | 真实来源按 A 文档记录；未知留空，不填假固件号 |
| `source_ref` | TEXT | 可空 | 本地串口名称或导入文件显示名等非敏感定位；不能替代来源/模式字段，不存凭据 |
| `started_at_utc_ms` | INTEGER | 非空 | PC 受理并启动会话时间 |
| `ended_at_utc_ms` | INTEGER | 可空 | 实际确认结束时间；`>= started_at_utc_ms`；崩溃恢复时若实际结束未知则保持空 |
| `status` | TEXT | 非空 | `CHECK IN ('RUNNING','COMPLETED','ABORTED','INTERRUPTED')` |

合法的持久状态转换只有 `RUNNING → COMPLETED / ABORTED / INTERRUPTED`；实际插入触发器要求初始必须 `RUNNING`，更新触发器只放行一次运行中到终态，终态不回到运行中。`RUNNING` 要求结束时刻为空，`COMPLETED`/`ABORTED` 必须有结束时刻且不早于开始，`INTERRUPTED` 可保留未知的空结束时刻。来源/模式/受测者/设备/配置/版本/起始时刻等字段插入后不可改，会话不可删。启动时把残留的 `RUNNING` 识别为 `INTERRUPTED` 并记录诊断属于后续服务启动恢复；不能补造结束时刻。重连/续传规则待协议确定，但都不把旧会话的中断缺口抹掉。

### 4.2 `raw_samples`（不可覆盖的原始样本）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 本地写入序号；只作稳定行标识，不能当作设备采样时钟 |
| `session_id` | INTEGER | 非空 | 外键 → `sessions.id`，`ON DELETE RESTRICT`，创建后不变 |
| `source_seq` | INTEGER | 可空 | 数据源给出的样本序号；合成源必填。真实协议序号是否有、位宽/回绕由 A 文档冻结，当前不假设 |
| `sampled_at_utc_ms` | INTEGER | 可空 | 有依据的设备/模拟采样时刻；真实只提供 tick 或没有时钟时留空，原值另放 `device_time_raw` |
| `device_time_raw` | INTEGER | 可空 | 设备原始时间/tick；真实协议未定义前不实现其语义，不能用 PC 时间填充 |
| `received_at_utc_ms` | INTEGER | 非空 | PC 接收/解码该项的 UTC 时刻，历史查询默认可依赖的接收时间 |
| `raw_adc` | INTEGER | 非空 | 源给出的原始整数 ADC 码值；不在此写“mV”或猜量程/极性。合法码值范围由来源配置/A 协议约束，不能用一个臆造全局 CHECK |
| `device_status_raw` | TEXT | 可空 | 源当时给出的原始状态码/文本（解码前的协议定义由 A 文档约束）；合成源定义自己的明确值，未知留空 |

实际约束/索引：`UNIQUE (session_id, source_seq)`（SQLite 允许多个 NULL）、`source_seq` 可空但非空时须 `>= 0`；`(session_id, received_at_utc_ms, id)` 与 `(session_id, sampled_at_utc_ms, id)` 查询索引。`raw_adc` 以 `typeof(raw_adc)='integer'` 强制整数，`STRICT` 表兜底；所有时间可空时须非负。插入触发器要求会话 `RUNNING`，模拟会话必须有 `source_seq`；原始样本禁止改删。若 A 的协议序号会回绕或重传，步骤 12 在接受真实数据前必须先按文档规范化内部序号/去重语义并评审本约束，不允许静默覆盖。

### 4.3 `acquisition_gaps`（明确的缺口，不能用假样本填）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 缺口标识 |
| `session_id` | INTEGER | 非空 | 外键 → `sessions.id`，`ON DELETE RESTRICT` |
| `after_sample_id` | INTEGER | 可空 | 外键 → `raw_samples.id`；可空表示会话开始即无有效数据；非空时必须同会话 |
| `missing_from_seq` / `missing_to_seq` | INTEGER | 均可空 | 已知缺失的源序号范围；未知就保持空，不能编造 |
| `started_at_utc_ms` | INTEGER | 非空 | 缺口开始/首次发现时间（UTC，PC） |
| `ended_at_utc_ms` | INTEGER | 可空 | 恢复后结束时间；`>= started_at_utc_ms`；持续中断保持空 |
| `kind` | TEXT | 非空 | `CHECK IN ('SEQ_GAP','TIME_GAP','DISCONNECT','REPLAY_MISSING','PROCESSING_GAP','OTHER')`；写库失败导致的中止由会话/错误记录体现 |
| `detail` | TEXT | 可空 | 非敏感技术说明；不含真实身份信息 |

实际表对序号范围非负、`missing_to_seq >= missing_from_seq`、结束时刻不早于开始作检查；插入后只能给尚未结束的缺口一次性设置 `ended_at_utc_ms`，其余字段不可改、记录不可删。`after_sample_id` 外键保证引用存在；其必须与缺口同会话的业务血缘将在步骤 05/07 服务层校验并测试，本步没有声称已用触发器完成该跨表约束。显示/趋势在该区间断线或置灰，不能连成看似连续的曲线。序号/超时/断开的真实判定见待 A 清单。

## 5. 处理结果、告警与确认

### 5.1 `processed_samples`（逐原始样本的滤波输出）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 行标识 |
| `raw_sample_id` | INTEGER | 非空 | 外键 → `raw_samples.id`，`UNIQUE`，`ON DELETE RESTRICT`；一条原始样本至多一条当前正常处理输出 |
| `session_id` | INTEGER | 非空 | 外键 → `sessions.id`，便于分组校验/索引；必须等于原始样本的会话 |
| `filtered_value` | REAL | 非空 | 该算法版本的滤波标量输出，沿用明示 ADC 计数尺度，不称 mV |
| `config_snapshot_id` | INTEGER | 非空 | 外键 → `config_snapshots.id`；等于会话冻结快照 |
| `algorithm_version` | TEXT | 非空 | 产生该值的版本 |
| `computed_at_utc_ms` | INTEGER | 非空 | 计算/准备提交的时间（UTC） |

实际 `filtered_value` 必填且类型须 real/integer；`raw_sample_id` 全表唯一；插入触发器在原始样本存在时强制同会话、同会话冻结快照、同算法版本一致，其余不一致由外键/唯一约束兜底。全表不可改删；索引 `(session_id, computed_at_utc_ms, id)` 支持按会话/时间读取滤波序列。若该样本因处理失败没有输出，就不插入假的滤波值；原始样本仍在，界面/诊断标出结果缺口。

### 5.2 `processed_results`（一个窗口的心率、质量与状态）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 结果标识，供告警和报告引用 |
| `session_id` | INTEGER | 非空 | 外键 → `sessions.id`，`ON DELETE RESTRICT` |
| `window_start_sample_id` | INTEGER | 非空 | 外键 → `raw_samples.id`；窗口首个原始样本（含） |
| `window_end_sample_id` | INTEGER | 非空 | 外键 → `raw_samples.id`；窗口末个原始样本（含），同一会话且不早于起点 |
| `result_status` | TEXT | 非空 | `CHECK IN ('OK','INVALID')`；运行中“预热/计算中”不落成有效结果 |
| `heart_rate_bpm` | REAL | 可空 | 仅 `OK` 有值且 `> 0`；`INVALID` 必须 NULL；不把 0/占位值当心率 |
| `quality_score` | REAL | 可空 | 若算法给出则 `CHECK (quality_score BETWEEN 0 AND 100)`；无评分依据可空，不能写虚假 0 |
| `quality_grade` | TEXT | 非空 | `CHECK IN ('GOOD','FAIR','POOR','INVALID')`；步骤 06 固定分数/分档映射 |
| `quality_reason` | TEXT | 可空 | 质量原因代码/简述，由算法定义（如噪声、接触等仅在算法确有该判据时使用） |
| `result_reason` | TEXT | 可空 | 无效原因代码，例如预热、窗口不足、无信号、噪声过大；实际代码表在步骤 06 固定，不根据猜测的医学条件造值 |
| `config_snapshot_id` | INTEGER | 非空 | 外键 → `config_snapshots.id`；等于会话冻结快照 |
| `algorithm_version` | TEXT | 非空 | 产生该结果的版本，等于会话版本 |
| `computed_at_utc_ms` | INTEGER | 非空 | 结果计算/准备提交的时间（UTC）；不是设备采样时刻的替代 |

实际字段联动：`OK` 时心率非空、`quality_grade IN ('GOOD','FAIR','POOR')`；`INVALID` 时心率为空且 `quality_grade='INVALID'`。插入触发器核对窗口起止样本存在、同会话、会话冻结快照与算法版本一致；`CHECK` 要求结束样本 ID 不早于开始 ID。唯一约束 `(session_id, window_start_sample_id, window_end_sample_id, config_snapshot_id, algorithm_version)` 防止重复提交同一结果；全表不可改删。质量的医学/算法含义不在数据库决定。

实际索引：`(session_id, computed_at_utc_ms, id)`、`(session_id, window_end_sample_id, id)`，支持趋势、告警和时间范围查询。告警只引用 `result_status='OK'` 且满足当时规则的记录，`INVALID` 不产生数值告警。

### 5.3 `alerts`（触发事实，只追加）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 告警标识 |
| `session_id` | INTEGER | 非空 | 外键 → `sessions.id`，`ON DELETE RESTRICT` |
| `result_id` | INTEGER | 非空 | 外键 → `processed_results.id`，`ON DELETE RESTRICT`；须为同会话 `OK` 结果 |
| `rule_id` | INTEGER | 非空 | 外键 → `alert_rules.id`，`ON DELETE RESTRICT`；触发时实际规则版本 |
| `rule_version` | INTEGER | 非空 | 当时的规则显示版本，便于不可变留痕核对 |
| `alert_kind` | TEXT | 非空 | `LOW_BPM` / `HIGH_BPM`，与越过的阈值一致 |
| `threshold_bpm` | REAL | 非空 | 该次实际越界的阈值（低值或高值），不是后来修改后的值 |
| `measured_bpm` | REAL | 非空 | 触发依据的测量心率，与结果/当时规则判定相符 |
| `quality_grade` | TEXT | 非空 | 当时结果质量档位；告警不是诊断 |
| `triggered_at_utc_ms` | INTEGER | 非空 | 服务实际确认触发/提交的 UTC 时间；与结果时间关系在步骤 08 固定 |

实际唯一约束 `(result_id, rule_id, alert_kind)` 防同一结果重复触发。插入触发器核对：结果/会话一致、结果 `OK`、规则版本号等于规则行版本、`measured_bpm` 等于结果心率、质量档位等于结果档位，阈值与 `LOW_BPM`/`HIGH_BPM` 方向匹配且实际值已越过（低值 `<= lower_bpm`，高值 `>= upper_bpm`，等号边界留给步骤 08 明确）。`alerts` 全表禁改删，确认是另一追加行。`min_duration_ms`/`cooldown_ms`、规则是否当时启用及去重策略由步骤 08 的 AlertService 在事务中判断；数据库触发器只保存已判定事实，不代表持续/冷却算法已经实现。

### 5.4 `alert_acks`（确认处理事实，只追加）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 确认记录标识 |
| `alert_id` | INTEGER | 非空 | 外键 → `alerts.id`，`UNIQUE`，`ON DELETE RESTRICT`；一条告警一条最终确认 |
| `acknowledged_by` | TEXT | 非空 | 操作者教学标签（去空白后非空，长度上限步骤 08 定），不要求真实身份 |
| `acknowledged_at_utc_ms` | INTEGER | 非空 | 确认实际提交时间；不能早于对应触发时间 |
| `note` | TEXT | 可空 | 操作备注，提示不要填真实身份/医疗隐私 |

实际触发器要求 `acknowledged_at_utc_ms >= alerts.triggered_at_utc_ms`；`alert_acks` 全表禁改删，每条告警最多一行。告警当前是否已确认由有无本表行推导，不改写/删除 `alerts`。确认不是“问题已消除”或“治愈”，只表示操作者已知悉；后续解除状态若需要另设事件，不在 v1 偷写成确认的反义。

## 6. 步骤 12 校准与步骤 10 导出记录

### 6.1 `calibration_records`（真实校准审计外壳，待 A 文档）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 校准记录标识 |
| `device_id` | INTEGER | 非空 | 外键 → `devices.id`，`ON DELETE RESTRICT`；只允许真实设备 |
| `operator_label` | TEXT | 非空 | 操作者教学标签 |
| `started_at_utc_ms` / `finished_at_utc_ms` | INTEGER | 开始非空，结束可空 | 真实校准流程 PC 侧时间；结束时 `>=` 开始 |
| `outcome_code` | TEXT | 可空（拟定） | 只使用 A `calibration.md` 冻结的结果代码；文档未定前不建合法值集合、不显示“已校准” |
| `protocol_version` / `firmware_version` | TEXT | 可空 | 交接时实际确认的版本；未知留空，不能猜 |
| `parameters_json` | TEXT | 非空，默认 `{}` | 按 A 文档冻结的校准步骤、参数、设备响应/判定依据；不预先编造步骤或判定规则 |
| `note` | TEXT | 可空 | 非敏感补充 |

实际表强制参数 JSON 对象、结束时刻不早于开始；插入触发器拒绝 `SIMULATED` 设备的校准记录，只允许 `REAL`。设备/操作者/开始/协议/固件等身份字段更新受保护，允许后续填写完成时刻/结果/参数/备注，本步不实现真实校准流程或删除规则。在 A 文档发布前，这张表只是审计外壳，不插入任何真实校准记录；步骤 05 的模拟流程若含“模拟校准演示”，只能是运行时的明确模拟事件，不得写成真实校准成功或据此把真实设备显示为已校准。版本适用范围、重新连接后是否失效、失败/中止代码等列入待 A 清单，步骤 12 再定稿其业务语义。

### 6.2 `export_records`（导出审计，PDF/CSV）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 导出标识 |
| `created_at_utc_ms` | INTEGER | 非空 | 写入本次导出成功/失败结果的 UTC 完成时刻；不以文件选中保存对话框的时间代替 |
| `format` | TEXT | 非空 | `CHECK IN ('PDF','CSV')`；PDF 为原生 Qt 生成，CSV 为 Qt 文本流 |
| `status` | TEXT | 非空 | `CHECK IN ('SUCCESS','FAILED')`；失败时不得有成功文件宣称 |
| `time_basis` | TEXT | 非空 | `CHECK IN ('RECEIVED','SAMPLED')`；说明范围筛选/分桶所依据的时间 |
| `time_start_utc_ms` / `time_end_utc_ms` | INTEGER | 非空 | 本次半开区间 `[start,end)`，`end > start` |
| `origin_filter` | TEXT | 可空 | 可空表示未按来源筛选；否则只用 `SIMULATED`/`REAL`，不能悄悄混同说明 |
| `filters_json` | TEXT | 非空 | 会话/受测者/告警状态等实际筛选条件及聚合桶设置，不含凭据 |
| `display_timezone_id` | TEXT | 非空 | 例如 `Asia/Shanghai`；记录导出时显示时区，报告同时展示 UTC 偏移 |
| `output_display_name` | TEXT | 可空 | 成功或尝试输出的文件名/显示名（不含敏感路径）；报告正文内不写本机用户目录 |
| `failure_reason` | TEXT | 可空 | 失败时的非敏感原因；成功可空 |

实际表强制 PDF/CSV、SUCCESS/FAILED、RECEIVED/SAMPLED 枚举、半开区间 `end > start`、来源筛选枚举及 JSON 对象筛选器，整表禁改删作为追加审计事实。若生成过程中失败，只记录真实失败状态；不能因界面曾提示“导出成功”而保留成功记录。导出的文件与数据库读在同一一致快照、同一筛选口径下产生属于步骤 10 的报告服务责任；报告/文件内容须含来源、回放、教学非诊断声明。

## 7. 核心业务不变量与验证入口

| 编号 | 不变量 | 步骤 03 起的验证方向 |
|---|---|---|
| DI-01 | 原始 ADC 为整数，来源/模式由会话继承，回放不被改标 | 存储约束正反例；步骤 05 内存源校验 rawAdc 0–4095、回放读入仍为 SIMULATED/REPLAY；步骤07起同源模式写入原始表，A原回放只读复核两档均保留SIMULATED/REPLAY且ADC整数范围正确 |
| DI-02 | 有效心率不为空且指向原始窗口、配置、算法版本；无效心率为空 | 约束正反例、跨会话窗口拒绝、预留结果无值 |
| DI-03 | 每个会话使用一个冻结配置；新保存不修改旧版本 | 存储快照禁改删、单事务版本递增/失败回滚、重开读取、运行中保存新版本不替换会话冻结副本 |
| DI-04 | 告警只能引用有效结果和当时规则版本；确认不删除/改写触发 | 阈值变更后旧告警保留原值；重复/并发触发与确认幂等 |
| DI-05 | 缺口有记录，图表断线，不插值成真实样本 | 合成丢包/回放缺段/中断测试，检查明细、趋势和导出 |
| DI-06 | SQLite 是统计/告警/导出事实来源，环形缓存的淘汰不影响它们 | 超过缓冲容量、重启后历史与告警仍在 |
| DI-07 | 外键约束、唯一约束和事务在失败时回滚，不留下半个业务事实 | 约束/回滚/重启后完整性/索引执行计划检查 |
| DI-08 | 备份可恢复为同一完整事实集；恢复校验不通过时拒绝启动写入 | 步骤 03 的备份→破坏/隔离→恢复→查询/校验用例 |
| DI-09 | 真实设备无数据不显示在线/已校准；校准/串口不猜 | 空库和断连 UI 测试；步骤 12 逐项对照 A 冻结文档 |

截至步骤 03，数据库结构、迁移、仓储关键往返、约束拒绝、批次回滚、告警/确认留痕、索引计划以及备份恢复/拒绝篡改已在自动测试验证，详见 [存储层实现说明](storage.md) 第 8 节。步骤 05 已由 `tst_acquisition` 验证：配置模型边界与规范化 JSON、三个持久版本及临时触发器注入数据库插入失败后的回滚/版本号不跳号、重开数据库恢复最新版本、运行中新增版本不改当前冻结副本，以及合成与回放的内存批次/时序/缺口；详见 [配置、模拟数据源与合成回放](synthetic-acquisition.md)。步骤 05 本身**不写会话、原始样本或处理结果**；其内存/预览计数不是持久业务事实。**步骤 07–11 已把独立的持久监测会话接入上述既有表**（模式仍 v4），DI-01–DI-06 的模拟持久链路已由服务实现并经真实注入/A 原回放/只读导出复核；真实采集、真实校准/串口与全量故障注入仍不在本次验证范围。下面第 9 节记录实际写入口径、修复后的边界和复核证据。

## 8. `app_users`（模式 v3 起：本机应用账号与可选资料）

成员先要求注册和登录（这两步不要求绑定手机），随后要求登录后的设置可改昵称、改密码、绑定手机号和退出登录。账号与这些可选资料保存在这一张独立表；它**不存**邮箱、验证码或任何第三方身份，也**不保存明文密码、可逆加密密码、默认账号或默认口令**。账号 `login_id` 仅是应用访问 ID，不等于受测者教学假名；教学业务表与账号表没有外键关联，不把登录身份或手机号写入观测数据。手机号是本机可选资料，用于该账号的脱敏展示/更新，不参与登录、找回密码或教学业务。

| 列 | SQLite 声明 | 约束与语义 |
|---|---|---|
| `id` | INTEGER | 主键，自动递增的教学应用账号标识 |
| `login_id` | TEXT | 非空、`COLLATE NOCASE UNIQUE`；等于 trim 后长度 3–32，只允许 ASCII 字母/数字/下划线/点/短横线；仅大小写不同视为重复 |
| `role` | TEXT | 非空，`CHECK IN ('USER','ADMIN')`；是应用账号角色，不是医疗或受测者分类 |
| `nickname` | TEXT | 非空，默认 `'本地用户'`；`CHECK(nickname = trim(nickname) AND length(nickname) BETWEEN 1 AND 24)`，服务另外排除控制/格式/换行字符并先 trim。新注册账号由服务写入 `login_id` 作初始昵称；v3 迁移把 v2 既有账号昵称也回填为原 `login_id`（最多 24 字符）；修改登录 ID 或角色不会改它。 |
| `phone_number` | TEXT | 可空；非空时必须为 `1` 开头、第二位 `3–9`、后续九位均为数字的 11 位本机格式（GLOB 校验）；只允许该账号一条当前绑定，不存短信验证码或运营商核验结果。 |
| `password_salt` | BLOB | 非空，`typeof='blob'`、长度恰为 16 字节；由系统随机数生成，每账号独立。修改密码时使用新随机盐重算。 |
| `password_hash` | BLOB | 非空，`typeof='blob'`、长度恰为 32 字节；PBKDF2-HMAC-SHA256 派生值，不是明文 |
| `kdf_algorithm` | TEXT | 非空且必须为 `PBKDF2-HMAC-SHA256`；固定当前唯一支持算法 |
| `kdf_iterations` | INTEGER | 非空，`CHECK BETWEEN 100000 AND 10000000`；服务新写入使用 210000 次迭代，测试验证该值 |
| `is_active` | INTEGER | 非空、默认 1、仅 0/1；停用后认证失败。当前未实现账号管理界面，停用能力由服务/仓储测试验证 |
| `created_at_utc_ms` | INTEGER | 非空，UTC Unix 毫秒且 `>=0` |
| `updated_at_utc_ms` | INTEGER | 非空，`>= created_at_utc_ms`；服务插入时与创建时间一致，成功登录只更新最近登录列；修改昵称、密码或手机号时更新此列，不虚写最近登录时间 |
| `last_login_at_utc_ms` | INTEGER | 可空；无成功登录为 NULL，否则 `>= created_at_utc_ms`。只有成功认证后更新，失败/停用/错角色不更新 |

表是 `STRICT`。v3 的 `CREATE UNIQUE INDEX ux_app_users_phone_number ON app_users(phone_number) WHERE phone_number IS NOT NULL` 保证非空手机号不重复绑定，同时允许多个未绑定账号。SQLite CHECK、唯一约束和迁移升级通过 `tst_auth` 的 v1/v2 升级、非法 BLOB/枚举/重复/手机号格式、失败回滚与重绑释放等测试验证；`tst_auth` 还验证相同明文密码的两账号各有不同随机盐/不同派生结果、散列与盐栏均不含明文、首次管理员与普通注册的角色安全、错密码/错角色/停用统一拒绝及成功后最近登录时间已写。昵称、手机号脱敏、唯一/重绑、改密重新加盐与旧密码失效、失败不落库也由服务与 Qt 界面测试验证。v3 备份与恢复由 `tst_storage` 覆盖，账号行及新增列计入一致的备份清单。

空库可直接通过 “注册用户账号” 调用 `registerUser` 创建 `USER`，事务内再次检查重复 ID。登录后可在 `AccountSettingsDialog` 改本人昵称、密码、绑定本机手机号或退出返回登录页；服务按当前账号 ID 更新并验证旧密码。认证和设置的契约、界面与证据见 [本地账号注册、登录与账户设置](authentication.md)。管理员用户管理、注销账号、短信验证或通过手机号找回/重置密码尚未实现；手机号唯一只是本机资料约束。

## 9. 步骤 07–11 实际写入与验收修复口径（模式 v4 不扩容）

- **会话**：`sessions.origin/input_mode` 沿用选定设备与回放/生成模式；配置快照与当时有效告警规则版本在开始前冻结。正常完成写 `COMPLETED` 且 `ended_at_utc_ms` 非空；操作者主动停止写 `INTERRUPTED`（界面可以在完成后显示“已停止”，数据库不写非枚举 `STOPPED`）且写真实结束时间；来源/写入致命错误写 `ABORTED` 及真实错误说明。不能以 `RUNNING` 残留冒充完成或停止。
- **样本/结果**：`raw_samples` 永远整数 ADC、`raw_adc 0..4095`，采集时刻按源时间、接收/处理时刻按真实写入时钟。`processed_samples` 同源序号一一对应，不改写原始值。结果窗口只引用本会话冻结快照、当次实际算法版本及完整连续有效窗口；无效结果 `bpm NULL`、不参与有效统计。异常/断流后未完成窗口不产生伪造心率；新数据重新预热。真实硬件固件/协议在合成导出中明确“未提供（SIMULATED 模拟数据）”，不猜造。
- **缺口**：每个 `SourceGap` 写 `acquisition_gaps`，范围是真实未到样本的闭区间起止序号，`after_sample_id` 指向前一真实已到样本；回放为 `REPLAY_MISSING`、生成丢点为 `SEQ_GAP`，保留缺号，不补零成原始样本。聚合/趋势遇缺口断开；`HistoryGap` 的 `configSnapshotId` 来自关联会话快照，无有效快照时是 `-1`，不伪造“配置快照#0”。
- **告警/确认**：每次启动只使用当时一个有效规则版本；仅有效心率严格越限且持续达到门槛后写 `alerts`，冷却期内同规则不重复触发；断流/无效/不足质量不可触发，恢复需重新计时。阈值、实测、rulesVersion、resultId、sessionId、时间等事实保持原样；确认只在 `alert_acks` 追加且一告警至多一条。未确认时 `confirmed_by/confirmed_at_utc_ms/note` 为空，报告不得把空值填成“已确认”或编造确认时间。
- **历史/导出**：历史范围以上述 UTC 毫秒半开区间解释，按来源与可选对象过滤；桶内有效/无效分别保留真实计数，不把无效/缺失计作有效心率。成果 CSV 固定 43 列、UTF-8 BOM，行类型由 `record_type` 对齐：`RAW`、`PROCESSED`、`RESULT`、`GAP` 各用自己的列语义；未填列空，不写伪造 0。PDF 由 Qt 原生绘制，与 CSV 采用同口径数据及筛选/时区/非诊断声明；导出临时文件原子落盘，真实成功/失败追加到 `export_records`。验收中的 50 Hz 全回放数据行 16,677（RAW 7,999 + PROCESSED 7,999 + RESULT 677 + GAP 2），100 Hz 为 32,651（15,999 + 15,999 + 651 + 2），另含每档一条真实确认记录。
- **验证边界**：2026-12-28 修复六项见 [monitoring-workflow.md](monitoring-workflow.md)；既有六套 CTest 6/6 仅回归，不代表新增自动覆盖；对 A 原回放/验收文件的隔离只读复核显示状态、结束时间、原码/滤波/结果/缺口/告警与确认、CSV/PDF 数据一致。没有新增迁移、测试文件或修改其它仓库交付物。真实串口、真实校准、长期稳定性与全路径故障注入不在本版本验证范围。
