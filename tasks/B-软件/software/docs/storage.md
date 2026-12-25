# 步骤 03：SQLite 存储层实现与验收记录

| 项目 | 内容 |
|---|---|
| 文档编号 / 版本 | SW-STORE-001 / v1.0 |
| 日期 | 2026-12-25 |
| 依据 | [软件任务卡](../../任务卡.md) B-SW-v0.4 步骤 03、[数据字典](data-dictionary.md)、[需求追踪表](requirements-traceability.md) |
| 状态 | **步骤 03 验收时点的历史记录：当时已实现；Release 构建、10 个存储测试检查项与 CLI 空库备份恢复演练通过** |
| 后续变化 | 2026-12-25 后续成员增补本机注册/登录与账户设置，依次追加 `0002_local_accounts.sql`、`0003_account_profile.sql`；步骤 04 再追加 `0004_subject_directory_update.sql`，当前模式为 **v4**、15 张表、17 个显式索引、4 个内嵌迁移。`PulseLab.exe` 现会打开本地库，先登录，进入后可在工作台左下角打开账户设置，界面 1 已接受测者与模拟设备目录（见[认证与账户设置说明](authentication.md)、[目录验收](subject-device-directory.md)）。本文下列“仅 v1 / 主窗口不打开库 / 16 个索引”等表述均为步骤 03 当时范围，不代替当前事实 |
| 技术栈 | C++17（MSVC 19.52）、Qt 6.8.3 `Core` + `Sql`（QSQLITE）、SQLite 3.49.1；无 Python、无 Web、无硬件访问 |

本步把步骤 01 的逻辑草案落成真实的本地数据库：步骤 03 当时是 14 张 `STRICT` 表（v2/v3 账号增补后共 15 张，含 `app_users`）、16 个显式索引（v3 增唯一部分索引后共 17 个）、外键/检查/唯一约束、不可变审计触发器、参数化仓储、显式事务，以及带摘要清单的备份和隔离恢复。步骤 03 当时只交付存储库和管理命令行，**主窗口尚未调用存储库**；随后账号增补的 `AccountRepository` 已由本地认证/设置服务使用，步骤 04 起界面 1 通过 `SubjectDeviceService` 调用 `StorageRepository`，界面 2–6 仍未接教学仓储，界面不直接拼 SQL。

## 1. 交付物与职责

| 位置 | 职责 |
|---|---|
| [`db/0001_initial_schema.sql`](../db/0001_initial_schema.sql) | 唯一初始模式脚本；`-- @@statement` 分隔语句，整文件为一个迁移事务 |
| [`db/db.qrc`](../db/db.qrc) | 把迁移 SQL 编进静态库资源 `:/pulselab/db/migrations`，运行时不依赖当前目录 |
| [`src/storage/storage_paths.*`](../src/storage/storage_paths.h) | 根据可配置根目录推导并创建数据库、备份、导出、附件四个子目录 |
| [`src/storage/database.*`](../src/storage/database.h) | 拥有一个具名 `QSqlDatabase` 连接；配置安全 pragma；迁移、显式事务、关闭清理 |
| [`src/storage/migrations.*`](../src/storage/migrations.h) | 读取内嵌迁移、核对名称与 SHA-256、逐版本执行并记录 |
| [`src/storage/storage_types.h`](../src/storage/storage_types.h) | 领域值对象/DTO；缺省可空字段用 `std::optional`，`rawAdc` 保持 `qint64` 整数 |
| [`src/storage/storage_repository.*`](../src/storage/storage_repository.h) | 仅用绑定参数的增改查、原始/处理批次事务、告警筛选与确认；不生成测量或告警业务规则 |
| [`src/storage/storage_error.*`](../src/storage/storage_error.h) | 稳定错误分类：SQLite 约束/触发器冲突统一为 `DB_CONSTRAINT`，其余 SQL 失败为 `DB_QUERY`；管理与备份有各自错误码 |
| [`src/storage/backup_service.*`](../src/storage/backup_service.h) | 一致性在线备份、字节摘要/完整性/外键/模式校验、空目标原子式恢复 |
| [`src/tools/pulselab_db.cpp`](../src/tools/pulselab_db.cpp) | 原生 C++/Qt 管理命令：`init`、`info`、`backup`、`validate-backup`、`restore-backup` |
| [`tests/tst_storage.cpp`](../tests/tst_storage.cpp) | 8 个 Qt Test 测试方法（加初始化/清理共 10 个通过项），使用临时目录，不依赖硬件或网络 |

`pulselab_storage` 是静态库，链接 `pulselab_domain`、`Qt6::Core`、`Qt6::Sql`。`pulselab_db` 链接该库。步骤 03 当时主窗口 `PulseLab` 尚未链接/打开数据库；认证增补后主程序打开本地库供账号服务使用；步骤 04 起界面 1 通过目录服务读写受测者与模拟设备，界面 2–6 仍未接入教学仓储，也不会写演示测量数据。存储层是业务服务与 UI 的事实入口，界面不得绕过分层。

## 2. 数据目录与配置

`StorageLocations::fromRoot(rootDir)` 将根目录规范为绝对干净路径，并派生：

```text
<root>/
  db/pulselab.sqlite3    业务数据库（运行时另可能出现同名 -wal、-shm）
  backups/              CLI 未指定目录时的备份位置
  exports/              后续导出落点（本步只创建目录，不导出）
  attachments/          后续私有附件落点（本步只创建目录，不使用）
```

根目录优先级：显式参数（CLI `--data-root`、代码 `StorageLocations::fromRoot`）高于环境变量 `PULSELAB_DATA_DIR`，再高于 `QStandardPaths::AppLocalDataLocation`。本机 Windows 应用组织/应用名均为 `PulseLab`，默认位于用户本地应用数据目录，不在安装目录或源码目录；管理命令同样设置组织名 `PulseLab`，程序名 `PulseLabDB`。不写注册表，不写系统全局配置。`prepare()` 创建缺失目录，失败返回 `STORAGE_LAYOUT`；数据库路径若已是目录则拒绝打开。

## 3. 连接、安全设置与迁移

`Database::open(locations)` 每次创建独立具名连接（原子计数 + UUID 后缀），复制被禁止；同一线程内可开多个独立连接，**每个线程必须有自己的 `Database` 对象，不跨线程传递 QSqlDatabase**。析构时若有活动事务先回滚，再关闭并移除连接。

打开时执行并核对：

- `PRAGMA foreign_keys = ON`，随后查询 `foreign_keys` 必须为 1；
- `QSQLITE_BUSY_TIMEOUT=5000` 与 `PRAGMA busy_timeout=5000`；
- `PRAGMA journal_mode=WAL` 并确认返回 `wal`；
- `PRAGMA synchronous=FULL`；`PRAGMA temp_store=MEMORY`。

打开/迁移的顺序是：配置连接 → 确保 `schema_migrations` → 核对已知历史 → 按顺序应用缺失版本 → 再完整核对。`schema_migrations(version, name, checksum, applied_at_utc_ms)` 由迁移代码以 `STRICT` 表引导创建。迁移文件编号须从 1 连续且名称唯一；`checksum` 是规范化文本（统一 LF、去首尾空白后 UTF-8）的 SHA-256。每个迁移的所有语句和成功记录在同一事务内提交，失败回滚。已有库若记录未知的更新版本、名称/摘要不符、版本缺口，分别以 `SCHEMA_TOO_NEW`、`SCHEMA_CHECKSUM_MISMATCH`、`MIGRATION_GAP` 等拒绝静默继续。全新文件初始化失败时关闭连接并清理该次产生的数据库及 WAL/SHM，不留下半初始化库；已有库失败不删除原文件。

步骤 03 验收时目录只有 `0001_initial_schema.sql`（`initial_schema`，模式版本 1）；后续依次追加 `0002_local_accounts.sql`、`0003_account_profile.sql` 与步骤 04 的 `0004_subject_directory_update.sql`，当前模式为 v4；旧库只追加缺失迁移并保留教学/账号记录（`tst_auth::migrationAddsLocalAccountsTable` 与 `profileMigrationBackfillsNicknameFromLoginId` 已验证）。正常重复打开/执行初始化是无操作，不重建、不重置数据。迁移没有“删库重建”退路；后续升级只能追加更高编号文件。

## 4. 实际模式摘要

步骤 03 的 14 张教学/引导表全部使用 SQLite `STRICT`；v2 的 `app_users` 同样为 `STRICT`，现共 15 张。完整字段/语义见 [数据字典](data-dictionary.md)；DDL 是唯一可执行依据。

| 分组 | 表 | 关键数据库保证（实际 DDL/触发器） |
|---|---|---|
| 迁移 | `schema_migrations` | 版本主键、名称唯一、摘要校验、应用时刻非负 |
| 档案与配置 | `subjects` | 假名去空白后 1–32 字、`NOCASE` 唯一；不可删除；仅启用/更新时刻可改 |
| | `devices` | 编号 4–64 字唯一；`SIMULATED` 必须以 `SIM-` 开头且后缀非空，`REAL` 不得用该前缀；来源/编号/登记时刻不可改、不可删 |
| | `config_snapshots` | 版本号正且唯一、采样率/窗口正、方法非空；两个参数列必须为合法 JSON 对象；全表不可改删（追加新版本） |
| | `alert_rules` | 版本正且唯一、`0 < lower < upper`、时长/冷却非负、启用值仅 0/1；全表不可改删 |
| 会话与采集 | `sessions` | 受测者/设备/配置外键；状态/来源/模式枚举；插入必为 `RUNNING`；设备来源必须与会话来源一致；只允许从 `RUNNING` 一次性进入终态；不可删 |
| | `raw_samples` | 原始 ADC 必为整数（不设臆造量程）、接收时刻非负必填；`(session_id, source_seq)` 唯一；仅 `RUNNING` 会话可写入；`SIMULATED` 必带序号；不可改删 |
| | `acquisition_gaps` | 缺口类型枚举、序号上下界非负且有序、结束时刻不早于开始；只能为未结束缺口设置一次结束时刻；不可删 |
| 处理结果 | `processed_samples` | 每条原始样本至多一条滤波输出；`filtered_value` 数值必填；触发器核对原始样本/会话/冻结快照/算法版本一致；不可改删 |
| | `processed_results` | `OK` 必有正心率且档位为 `GOOD/FAIR/POOR`，`INVALID` 必无心率且档位 `INVALID`；窗口首尾须同会话并与冻结快照/版本一致；同窗口/配置/算法唯一；不可改删 |
| 告警与确认 | `alerts` | 只可引用同一会话的 `OK` 结果及真实规则版本快照；须与实际心率、质量档位、规则阈值和低/高方向一致；`(result_id, rule_id, alert_kind)` 唯一；不可改删 |
| | `alert_acks` | 每条告警最多一条最终确认；操作者标签去空白后 1–64 字；确认时刻不得早于触发；不可改删，确认不触碰触发事实 |
| 后续业务外壳 | `calibration_records` | 只允许 `REAL` 设备的校准记录（模拟设备被触发器拒绝）；设备/操作者/起始/协议/固件身份字段更新受保护；参数须为 JSON 对象；本步不创建校准流程 |
| | `export_records` | PDF/CSV、SUCCESS/FAILED、RECEIVED/SAMPLED、来源筛选和时间半开区间约束；审计记录不可改删；本步不导出文件 |

全部外键使用 `ON UPDATE RESTRICT ON DELETE RESTRICT`。业务事实与审计事实由触发器追加后不可改删；`calibration_records` 的结束/结果字段留给步骤 12 完成真实流程，本步只冻结外壳。`PRAGMA foreign_keys` 每连接启用，不能只靠仓储代码自觉。

### 4.1 索引

步骤 03 当时的 DDL 实际创建 16 个显式索引（另有主键/唯一约束自动索引；后续 v3 增加 `ux_app_users_phone_number`，合计 17 个；步骤 04 的 `0004` 不增索引）：

- `sessions`：`(subject_id, started_at_utc_ms DESC)`、`(device_id, started_at_utc_ms DESC)`、`(origin, started_at_utc_ms DESC)`、`(status)`。
- `raw_samples`：`(session_id, received_at_utc_ms, id)`、`(session_id, sampled_at_utc_ms, id)`。
- `acquisition_gaps`：`(session_id, started_at_utc_ms, id)`。
- `processed_samples`：`(session_id, computed_at_utc_ms, id)`。
- `processed_results`：`(session_id, computed_at_utc_ms, id)`、`(session_id, window_end_sample_id, id)`。
- `alerts`：`(session_id, triggered_at_utc_ms, id)`、`(triggered_at_utc_ms, id)`、`(result_id)`、`(rule_id, rule_version)`。
- `calibration_records`：`(device_id, started_at_utc_ms, id)`；`export_records`：`(created_at_utc_ms DESC, id DESC)`。

自动测试使用 `EXPLAIN QUERY PLAN` 核对按会话/接收时间读原始样本、按结果时间读结果、按触发时间读告警确实使用上述索引，而不是只检查索引名存在。

## 5. 仓储、事务与查询

`StorageRepository` 构造时仅借用 `Database`，不另开连接。所有值通过 `QSqlQuery` 绑定参数；SQL 中动态插入的表名仅来自代码内固定常量。关键接口：

- 档案/配置：`insertSubject`、`setSubjectActive`、`insertDevice`、`setDeviceActive`、`insertConfigSnapshot`、`latestConfigSnapshot`、`insertAlertRule`、`latestAlertRule`；普通查询包含对应 `subject/device/configSnapshot/alertRule`。
- 会话：`insertSession`、`finishSession`、`session`；采集：`appendRawSamples`（原子有序批量，返回实际 ID）、`rawSamples`、`insertAcquisitionGap`、`closeAcquisitionGap`、`acquisitionGaps`。
- 处理：`appendProcessedSamples`、`processedSamples`、`appendProcessedResults`、`processedResults`、`processedResult`。
- 告警：`insertAlert`、`alerts(AlertQuery)`（按会话、UTC 半开时间区间、已/未确认筛选并带可选确认记录）、`acknowledgeAlert`、`alertAck`。
- 审计外壳：`insertCalibrationRecord`、`calibrationRecords`、`insertExportRecord`、`exportRecords`。

单行写、批量写和告警确认使用 `Database::beginImmediate` 发出的显式 `BEGIN IMMEDIATE`（写锁提前取得；嵌套事务以 `TX_ACTIVE` 拒绝，不静默吞掉）。失败或异常路径 `ROLLBACK`；原始样本、逐样本滤波、窗口结果各自批量为全有或全无。一次 `acknowledgeAlert` 在同一事务内追加确认并读取核对，重复/外键失败不留半条确认；告警触发本身不可被改写来“完成”确认。提交后才报告生成 ID；提交失败即便 SQLite 已分配 rowid 也不对外返回已保存 ID。

读取失败时单值返回 `std::nullopt`、列表返回空并设置 `StorageError`，调用者必须检查错误而不是把空当无记录。批内原始样本排序按输入顺序（同一会话）；查询原始样本按 `id`，缺省接收时间半开区间，结果按 `computed_at_utc_ms,id`，告警按 `triggered_at_utc_ms,id`。具体重载与参数默认值见头文件，不在此复制实现。

数据库只强制可表达的结构/血缘/方向事实，不代替业务规则：例如规则 `enabled` 是否为当前启用版本、连续时长、冷却去重、质量门槛、心率/滤波算法、配置参数支持集合、正常/异常阈值由步骤 05–08 的服务与算法决定；本步没有编造默认阈值或心率结果。`schema_migrations` 自身的篡改由每次打开/校验摘要发现，不使用业务触发器。

## 6. 备份与恢复

### 6.1 一致备份

`BackupService::createBackup(dir)` 要求该连接当前没有未结束的显式事务，否则 `BACKUP_TRANSACTION_ACTIVE`。使用 SQLite `VACUUM INTO` 从在线 WAL 连接生成事务一致的独立数据库文件，不复制正在变化的裸主文件或 `-wal/-shm`。流程：

1. 先写同目录 `.sqlite3.partial`（生成失败即删临时文件）。
2. 按 6.2 检查临时备份；失败则删除，不发布半成品。
3. 改名为 `pulselab-<UTC yyyyMMdd-HHmmss-zzz>-<8位随机>.sqlite3`。
4. 用 `QSaveFile` 写同名 `.json` 清单；若清单失败则删除已改名备份，避免看似可用。

清单字段：`format="pulselab-backup-manifest"`、`format_version=1`、`backup_file`、`created_at_utc_ms`、`schema_version`、`sha256`、`file_size_bytes`、`tables`（14 表的精确行数）。清单和数据库是同一目录的配套交付，不要拆开转存。

### 6.2 校验

`BackupService::validateBackupFile` 以只读连接打开文件，计算整文件 SHA-256，然后要求：

- 文件存在、正则文件且非空；
- `PRAGMA integrity_check` 唯一结果为 `ok`；
- `PRAGMA foreign_key_check` 无任何行；
- 用户表集合与已知 14 表**完全一致**（多表/少表/改名均拒绝）；
- `schema_migrations` 的版本、名称、SHA-256 与当前内嵌迁移目录完全一致（过旧/过新/被改不静默接受）；
- 逐表读取行数；若同名清单存在，摘要、文件字节数、模式版本必须与清单一致。

若手工只提供裸 `.sqlite3` 没有同名清单，当前实现允许仅靠结构/外键/摘要/模式校验建立信任，但不会凭空验证“原本来自哪次备份”；正式备份始终生成本地清单。损坏、截断、篡改、错误清单分别给出非零错误，不发布恢复库。

### 6.3 恢复隔离与不覆盖

`restoreBackup(backupFile, targetRoot)` 是**面向新空目录的离线管理操作**：

1. 目标必须不存在，或已存在但为空目录；非空/非目录直接 `RESTORE_TARGET_NOT_EMPTY`/`RESTORE_TARGET_NOT_DIRECTORY`，不改动任何现有内容。
2. 在写目标前先完整 6.2 校验源备份。
3. 在目标派生目录复制到 `db/pulselab.sqlite3.restoring`，复核复制件摘要等于已验证摘要。
4. 改名为正式库文件，再对目标位置重新做完整校验；任何失败清理本次新建的目标内容，原备份只读不被改动。
5. 返回目标、模式版本、摘要、逐表行数。应用若要使用恢复结果，应由调用方停止/关闭旧根连接并指向新根启动；不会热切换到正在运行的主窗口。

测试比较备份/恢复与源库逐表行数，确认恢复库与源数据库隔离：恢复后修改恢复库或源库互不影响；坏备份/被改清单/非空目标/覆盖式恢复均被拒绝且原目标保留。

## 7. 命令行演练

先按 [README](../README.md) 构建。以下在 `software` 目录、已把 `.qt\6.8.3\msvc2022_64\bin` 加到当前 `PATH` 的命令行执行；`--data-root` 也应在 `backup` 等读取源库的命令上给出，`validate-backup`/`restore-backup` 直接接收文件路径：

```bat
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\step03-cli\live-root init
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\step03-cli\live-root backup build\windows\step03-cli\backup
build\windows\bin\Release\pulselab_db.exe validate-backup build\windows\step03-cli\backup\<文件名>.sqlite3
build\windows\bin\Release\pulselab_db.exe restore-backup build\windows\step03-cli\backup\<文件名>.sqlite3 build\windows\step03-cli\restored-root
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\step03-cli\restored-root info
```

成功退出码 0；命令行用法错误 1 并打印 `ERROR [DB_USAGE]`；存储/校验错误 2 并打印 `ERROR [错误码] 说明`。`info` 不初始化新库（不存在时会失败）；`init` 同样幂等，不删除旧数据。`backup` 的第二个位置参数可省略，此时用根目录的 `backups`。CLI 只演示空库初始化与备份链路；非空业务数据、约束和篡改恢复由自动测试覆盖。

本次实际演练（2026-12-25，输出摘录）：

```text
$ pulselab_db --data-root build\windows\step03-cli\live-root init
PulseLab database ready
  schema version: 1
  journal mode:   wal
$ ... backup build\windows\step03-cli\backup
Backup created and validated
  schema version: 1
  bytes:         196608
  sha256:        cf4a93072ea3752a30cce2c72e3a9ea00153cacd2e6788e41099295ecea63af2
  ...（14 表：schema_migrations=1，其余 13 表=0）
$ ... validate-backup <生成文件>
Backup validation passed
$ ... restore-backup <生成文件> build\windows\step03-cli\restored-root
Restore completed and validated
$ ... restored-root info
PulseLab database ... schema version: 1 ... journal mode: wal ... 14 表
```

摘要/字节数属于该次空库快照，重跑时间戳、UUID、文件字节可能不同；以当次清单与命令实际输出为准。

## 8. 自动测试与验收结果

Release 全量构建后运行 `scripts\test.cmd`，CTest 注册两个套件（均 Qt offscreen、无网络/硬件）：

```text
1/2 Test #1: pulse_ui_smoke ................... Passed 2.20 sec
2/2 Test #2: pulse_storage .................... Passed 0.58 sec
100% tests passed, 0 tests failed out of 2
```

单独运行 `tst_storage.exe -o -,txt`：`Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted`。8 个测试方法与完成标准的对应：

| 测试方法 | 验证内容 |
|---|---|
| `migrationIsAtomicAndRepeatable` | `schema_migrations`、版本/名称/摘要；重复初始化版本不变；坏摘要/版本不被接受；新失败不留下半初始化文件 |
| `pathsPragmasAndIndexes` | 根优先级/独立子目录/中文路径与数据库文件；`foreign_keys`、`journal_mode=wal`、`synchronous`、`busy_timeout`；`EXPLAIN QUERY PLAN` 使用原始、结果、告警查询索引 |
| `repositoryRoundTripAndQueries` | 假名、模拟/真实设备、配置/规则版本、会话终态、原始/滤波/窗口结果、缺口、告警、确认、校准/导出外壳往返；来源/已填可空字段/半开时间筛选保持；本轮未单独写入 NULL 采样时刻 |
| `constraintsRejectInvalidFacts` | 去空白/长度/重复/来源前缀/正数/JSON/ID 外键等；不可变触发拒绝改删；来源不匹配、未运行会话写样本、错血缘/方向告警、重复确认、确认早于触发、模拟设备写校准等被拒 |
| `batchesRollbackWithoutPartialRows` | 原始样本重复序号导致整批回滚无半批；无效处理批次、处理/结果血缘错误回滚；提交成功返回 ID 与行数一致 |
| `alertsAndAcknowledgementsAreAppendOnly` | 已写入的触发/确认记录按原值回读，篡改/删除触发或确认被触发器拒绝；失败确认不新增半条；确认不会删除或覆盖触发 |
| `backupRestoreRoundTripAndIsolation` | 非空多表数据 → 一致备份 → 清单/SHA/各表行数 → 空目录恢复 → 清单行数比对、受测者/告警/确认关键字段抽查；源/恢复互相隔离；外键与模式完整 |
| `backupRejectsTamperingAndUnsafeTargets` | 文件位翻转/截断/摘要或清单不符被拒；非空目标、文件目标、恢复失败不覆盖原内容；只读/不完整备份不发布恢复库 |

`tst_storage` 在本工作区对 `tests/tst_storage.h` 显式生成 `tests/tst_storage_moc.cpp` 并关闭此目标的 AUTOMOC，避开中文目录路径下 MSVC 自动 MOC 的问题；它是 Qt 元对象代码，不替代业务测试源码。Release 预设的构建并发改为 1，避免本机 MSVC 18 在 `--preset --target tst_ui_smoke` 单目标构建时静默失败；`scripts\test.cmd` 已实际通过。

## 9. 边界与后续

- 本步没有台架数据、真实受测者或真实校准记录；`calibration_records` 仅外壳，不为 `SIMULATED` 设备写伪校准，不接入串口或任何硬件。
- 主程序六页仍是步骤 02 的原生界面预览，未开放真实 CRUD/监测/查询/导出；本步纯 CLI/库验收不等于完整软件验收。
- `VACUUM INTO` 备份可由同一连接在空闲时执行；恢复是**新空根**的离线恢复，不提供覆盖已有库或自动重启主程序。正式备份清单应和数据库一起保存；无清单裸文件的校验层级已在 6.2 明示。
- 数据库/仓储/触发器定义的是持久化事实与可追溯关系；模拟源、配置合法范围、滤波/心率/质量、告警持续/冷却/启用规则、历史聚合、PDF/CSV 导出仍按任务卡后续无硬件步骤实现，真实串口与校准联调保持最后。
