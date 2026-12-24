# 数据字典草案

| 项目 | 内容 |
|---|---|
| 文档编号 / 版本 | SW-DATA-001 / v0.1（步骤 01 草案） |
| 日期 | 2026-12-24 |
| 依据 | B-SW-v0.3、[架构设计](architecture.md)、课程任务书 |
| 状态 | **逻辑草案，待成员核对；不是建表脚本，尚未在 SQLite 中创建或验证** |

步骤 03 依据本草案编写可重复的正向迁移和约束测试。字段/枚举可在实现前评审修订，但必须同步更新本文件、架构和需求追踪表；不得让实际表悄悄偏离文档。真实校准/串口相关字段只冻结通用外壳，细节待 A 文档。

## 1. 通用约定

- 单个本地 SQLite 业务库；表名和列名用 `snake_case`，时间列以 `_utc_ms` 结尾。
- 绝对时间保存为 **UTC Unix 毫秒整数**（SQLite `INTEGER`，64 位），不是本地时间文本。显示时区由界面/导出记录保存。
- 主键为 `INTEGER PRIMARY KEY`（rowid 别名）。布尔值用 `INTEGER` 且 `CHECK (col IN (0,1))`。
- SQLite `TEXT` 存 UTF-8 文本；`REAL` 存浮点结果；原始 ADC 永远是 `INTEGER`，不得存为带单位的 REAL 文本。
- 每个连接执行 `PRAGMA foreign_keys = ON`；外键违规必须报错。业务事实不级联删除：受测者、设备、配置、规则通过停用/追加新版本维护，测量、处理、告警和确认受 `RESTRICT` 保护。
- `CHECK` 写在本文件表格中；步骤 03 对可验证的约束落成实际约束并测试。服务层仍需做语义校验（例如窗口两端属于同一会话），因为 SQLite 普通 CHECK 不能做跨表子查询。
- JSON 列只存 UTF-8 JSON 对象，由对应服务按算法/规则模式校验；未使用前不假定环境一定启用了 JSON1 扩展。若步骤 03 验证内置 SQLite 支持 `json_valid`，可再加数据库级检查。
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
| `checksum` | TEXT | 非空 | 对应迁移内容的校验值，启动时核对，防执行来路不明版本 |
| `applied_at_utc_ms` | INTEGER | 非空 | 实际应用时间（UTC 毫秒） |

### 3.2 `subjects`（受测者，只存教学假名）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 内部稳定标识 |
| `alias` | TEXT | 非空 | 教师分配的教学假名；去首尾空白后长度 1–32，`UNIQUE`；建议用 `COLLATE NOCASE` 防仅大小写不同的重名，具体规范化在步骤 04 测试 |
| `is_active` | INTEGER | 非空，默认 1 | `CHECK IN (0,1)`；停用不从历史删除，不能再用于新会话 |
| `created_at_utc_ms` | INTEGER | 非空 | 创建时间 |
| `updated_at_utc_ms` | INTEGER | 非空 | 最后修改，`>= created_at_utc_ms` |

不设真实姓名、身份证号、病历号、人脸、联系方式、地址等字段。备注若以后确有需要，单独评审并提示不得写可识别个人信息；v0.1 不设备注列。

### 3.3 `devices`（教学设备登记）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 内部稳定标识 |
| `device_code` | TEXT | 非空 | 设备/教学编号，去空白后长度至少 1，`UNIQUE`；合成设备使用保留前缀 `SIM-`，不得与真实编号混用；**登记后不可改号**，历史报告通过会话关联此原编号 |
| `display_name` | TEXT | 非空 | 教学显示名；不使用真实受测者身份 |
| `origin` | TEXT | 非空 | 设备来源，`CHECK IN ('SIMULATED','REAL')`；创建后不变，会话来源必须与设备一致 |
| `is_active` | INTEGER | 非空，默认 1 | `CHECK IN (0,1)`；停用保留历史 |
| `created_at_utc_ms` | INTEGER | 非空 | 登记时间 |
| `updated_at_utc_ms` | INTEGER | 非空 | 最后修改，`>= created_at_utc_ms` |

此表**不存**易失的 `online`、`calibrated` 布尔值，也不存伪造的传感器型号/固件。最近样本来自数据库真实记录；连接状态来自当前会话；校准只认步骤 12 定义的真实记录及有效性规则。设备编号格式、最大长度和真实状态枚举仍待 A 确认，服务不得据此写死真实在线。

### 3.4 `config_snapshots`（不可变配置版本）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 配置快照标识；被事实引用后禁改禁删 |
| `version_no` | INTEGER | 非空 | `UNIQUE`，`CHECK (version_no >= 1)`，递增显示版本 |
| `created_at_utc_ms` | INTEGER | 非空 | 保存版本时间 |
| `sampling_rate_hz` | INTEGER | 非空 | `CHECK > 0`；还须由服务按数据源能力/支持集合验证，不能仅因数据库接受就认为硬件可执行 |
| `filter_method` | TEXT | 非空 | 算法注册表中的方法代码，去空白非空；具体方法集合在步骤 06 固定，不在此猜造 |
| `filter_params_json` | TEXT | 非空 | 该方法参数的 JSON 对象；无参数用 `{}`，键/值/单位由步骤 06 算法注册表校验 |
| `hr_window_ms` | INTEGER | 非空 | 心率估计窗口时长，`CHECK > 0` |
| `hr_params_json` | TEXT | 非空 | 心率计算参数 JSON 对象；例如可包含算法实际采用的最小/最大心率和不应期等，**实际键、值域和单位由步骤 06 固定**，未支持键拒绝 |
| `note` | TEXT | 可空 | 教学版本备注，不含可识别个人信息 |

配置只追加新版本。会话启动时选定 `config_snapshot_id`，运行中若要改参数必须先停止；步骤 05/06 还需保存所选方法和参数模式的版本，避免同一快照在算法升级后被重新解释。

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

不在此预置所谓“正常范围”、诊断阈值或医学建议。规则采用只追加版本链：`version_no` 最大的行是当前有效规则版本（其 `enabled=0` 时停止新告警），旧版本只用于解释/查询历史，不并行评估。步骤 08 必须记录团队/教师确认的默认规则和持续时间/冷却逻辑；在新规则尚未确认前，可启用的规则集为空，界面显示“尚未配置教学阈值”，不能自行生成告警。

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

合法的持久状态转换只有 `RUNNING → COMPLETED / ABORTED / INTERRUPTED`；终态不回到运行中。启动时把残留的 `RUNNING` 识别为 `INTERRUPTED` 并记录诊断，不能补造结束时刻。重连/续传规则待协议确定，但都不把旧会话的中断缺口抹掉。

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

约束/索引草案：`UNIQUE (session_id, source_seq)`（SQLite 允许多个 NULL）；`(session_id, received_at_utc_ms)` 查询索引；`(session_id, id)` 支持顺序读取。若 A 的协议序号会回绕或重传，步骤 12 在接受真实数据前必须先按文档规范化内部序号/去重语义并评审本约束，不允许静默覆盖。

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

显示/趋势在该区间断线或置灰，不能连成看似连续的曲线。序号/超时/断开的真实判定见待 A 清单。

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

若该样本因处理失败没有输出，就不插入假的滤波值；原始样本仍在，界面/诊断标出结果缺口。索引 `(session_id, id)` 读取一条会话的滤波序列。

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

字段联动约束：`OK` 时心率非空、`quality_grade IN ('GOOD','FAIR','POOR')`；`INVALID` 时心率为空且 `quality_grade='INVALID'`。窗口端点只能由服务验证属于同一会话，不能取到别的会话样本。唯一候选 `(session_id, window_start_sample_id, window_end_sample_id, config_snapshot_id, algorithm_version)` 防止重复提交同一结果；步骤 06 若窗口切分另有需要，必须显式评审再调整。

索引候选：`(session_id, computed_at_utc_ms)`、`(session_id, window_end_sample_id)`，支持趋势、告警和时间范围查询。告警只引用 `result_status='OK'` 且满足当时规则的记录，`INVALID` 不产生数值告警。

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

唯一约束候选 `(result_id, rule_id, alert_kind)` 防同一结果重复触发。`min_duration_ms`/`cooldown_ms` 这一段事件是否已触发由 AlertService 在事务中依据既有规则版本和本次结果判断；规则持续等级/冷却边界需步骤 08 定义并做并发/重试测试，不能仅靠界面禁用按钮。

### 5.4 `alert_acks`（确认处理事实，只追加）

| 字段 | 类型 | 空/默认 | 约束与语义 |
|---|---|---|---|
| `id` | INTEGER | 主键 | 确认记录标识 |
| `alert_id` | INTEGER | 非空 | 外键 → `alerts.id`，`UNIQUE`，`ON DELETE RESTRICT`；一条告警一条最终确认 |
| `acknowledged_by` | TEXT | 非空 | 操作者教学标签（去空白后非空，长度上限步骤 08 定），不要求真实身份 |
| `acknowledged_at_utc_ms` | INTEGER | 非空 | 确认实际提交时间；不能早于对应触发时间 |
| `note` | TEXT | 可空 | 操作备注，提示不要填真实身份/医疗隐私 |

告警当前是否已确认由有无本表行推导，不改写/删除 `alerts`。确认不是“问题已消除”或“治愈”，只表示操作者已知悉；后续解除状态若需要另设事件，不在 v0.1 偷写成确认的反义。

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

在 A 文档发布前，这张表只是审计外壳草案，不插入任何真实校准记录；步骤 05 的模拟流程若含“模拟校准演示”，只能是运行时的明确模拟事件，不得写成真实校准成功或据此把真实设备显示为已校准。版本适用范围、重新连接后是否失效、失败/中止代码等列入待 A 清单，步骤 12 再定稿此表。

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

若生成过程中失败，只记录真实失败状态；不能因界面曾提示“导出成功”而保留成功记录。导出的文件与数据库读在同一一致快照、同一筛选口径下产生；报告/文件内容含来源、回放、教学非诊断声明。

## 7. 核心业务不变量与验证入口

| 编号 | 不变量 | 步骤 03 起的验证方向 |
|---|---|---|
| DI-01 | 原始 ADC 为整数，来源/模式由会话继承，回放不被改标 | 插入/查询各来源组合，检查报告文字与原始值不变 |
| DI-02 | 有效心率不为空且指向原始窗口、配置、算法版本；无效心率为空 | 约束正反例、跨会话窗口拒绝、预留结果无值 |
| DI-03 | 每个会话使用一个冻结配置；新保存不修改旧版本 | 快照不可变、版本递增、运行中改参被拒并提示停止 |
| DI-04 | 告警只能引用有效结果和当时规则版本；确认不删除/改写触发 | 阈值变更后旧告警保留原值；重复/并发触发与确认幂等 |
| DI-05 | 缺口有记录，图表断线，不插值成真实样本 | 合成丢包/回放缺段/中断测试，检查明细、趋势和导出 |
| DI-06 | SQLite 是统计/告警/导出事实来源，环形缓存的淘汰不影响它们 | 超过缓冲容量、重启后历史与告警仍在 |
| DI-07 | 外键约束、唯一约束和事务在失败时回滚，不留下半个业务事实 | 约束/回滚/重启后完整性/索引执行计划检查 |
| DI-08 | 备份可恢复为同一完整事实集；恢复校验不通过时拒绝启动写入 | 步骤 03 的备份→破坏/隔离→恢复→查询/校验用例 |
| DI-09 | 真实设备无数据不显示在线/已校准；校准/串口不猜 | 空库和断连 UI 测试；步骤 12 逐项对照 A 冻结文档 |

所有状态为“待实现/待验证”。步骤 03 的正式 DDL、迁移工具、测试记录是之后的工作，不能把本草案当成已经验证的数据库。
