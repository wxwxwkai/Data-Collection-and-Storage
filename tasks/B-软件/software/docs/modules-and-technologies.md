# 脉迹 PulseLab：项目模块与技术实现介绍

> 文档日期：2026-12-28  
> 适用范围：`Data-Collection-and-Storage` 项目的软件部分，对应 `tasks/B-软件/software` 当前代码。  
> 编写依据：`CMakeLists.txt`、`src/`、`db/`、`resources/`、`scripts/`、`tests/` 及已验收的步骤 01–11 实现。  
> 阅读提示：本文介绍“实际由什么代码、什么技术实现”，不是下一步开发计划。硬件侧的 ESP32 固件、串口协议与校准草案位于独立目录，尚未接入桌面软件。

## 1. 项目是什么

**脉迹 PulseLab** 是一套面向教学观察的**本地健康数据采集与监测桌面软件**。它围绕“脉搏信号从数据进入系统，到形成可回看、可导出的教学记录”这条主线，提供以下连续流程：

```text
启动应用
  ↓
管理员首次创建 / 用户注册 → 按角色登录
  ↓
管理受测者与模拟采集设备
  ↓
配置采样率、滤波与心率参数，保存不可变版本
  ↓
启动合成采集 → 滤波与心率计算 → 数据写入 SQLite
  ↓
教学阈值规则 → 异常告警 → 人工确认
  ↓
历史查询与趋势聚合 → PDF / CSV 报告导出
```

项目遵守两个重要边界：

1. **纯 C++ / Qt 原生桌面应用，不是 Web 应用**。界面、图表、PDF 都由 Qt 原生能力完成，运行时不依赖浏览器、WebView、Python、PySide6 或 PyQt。
2. **当前完成的是“无硬件完整软件闭环”**。桌面软件使用带明确 `SIMULATED` 标识的合成数据和合成回放；真实 ESP32 串口采集、硬件握手、实板校准联调仍属于后续步骤 12，不能把当前合成演示当作实测或医学诊断。

---

## 2. 总体技术栈

| 技术领域 | 采用的技术 | 在项目中的用途 |
|---|---|---|
| 编程语言 | **C++17** | 全工程统一语言；使用 RAII、`std::optional`、`std::deque`、`std::atomic`、移动语义等 |
| 桌面界面 | **Qt 6.8 Widgets**（本机基线 Qt 6.8.3，MSVC 2022 x64） | 原生窗口、登录注册、六个工作页面、设置弹窗、表格和输入控件 |
| 界面美化与图标 | **QSS 样式表、Fusion 风格、Qt Svg** | 统一的青蓝/海军蓝视觉、按钮与卡片、SVG 图标；嵌入 Qt 资源 |
| 自绘图形 | **Qt Gui / `QPainter`、`QPainterPath`、`QPixmap`** | 心形环、合成采样波形、实时原始/滤波双波形、历史趋势图、PDF 页面 |
| 数据存储 | **SQLite + Qt SQL（`QSqlDatabase` / `QSqlQuery`）** | 本地持久化、参数化 SQL、事务、聚合查询、版本迁移 |
| 数据库设计 | **SQLite STRICT 表、外键、CHECK/UNIQUE、索引、触发器、WAL** | 约束非法事实、保证版本只追加、保护历史数据不被改写或删除 |
| 并发与实时处理 | **`QThread`、`QMutex`、`std::atomic`、`QTimer`、值语义快照** | 后台采集/算法/落库线程与 GUI 解耦；暂停/停止控制；界面有界轮询 |
| 账号安全 | **PBKDF2-HMAC-SHA-256、随机盐、恒定时间比较** | 由 Qt Core 的密码散列/消息认证码与系统随机数能力实现；不存明文密码 |
| 报告导出 | **`QPdfWriter` + `QPainter`、UTF-8 BOM CSV、`QSaveFile`** | 原生生成 PDF、输出 43 列结构化 CSV、临时文件原子替换 |
| 测试 | **Qt Test + CTest** | 六套自动测试覆盖界面、认证、目录、配置/模拟采集、算法、存储；告警/历史/报告另有回放与只读对账证据 |
| 构建与工具链 | **CMake 3.24+、Visual Studio 18 2026 生成器 x64、MSVC、CMake Presets** | 生成静态库、可执行程序和测试；Release 为本机最终验证配置 |
| 自动化脚本 | **PowerShell 7（`scripts/pulselab.ps1` 与 `.cmd` 包装）** | 配置、构建、运行、测试、截图捕获；属于开发辅助，不是应用运行时依赖 |

**Qt 模块清单（`CMakeLists.txt`）：** `Core`、`Gui`、`Widgets`、`Svg`、`Sql`、`PrintSupport`、`Test`。工程不链接 `QtNetwork`、`QtWebEngine`、`QtWebView`，也没有 Web 前端、Node.js 服务或 Python 业务进程。

---

## 3. 软件总体架构

项目采用**分层架构 + 分离的静态库目标 + 依赖注入**，不是把所有代码堆在一个窗口类中。

```text
┌──────────────────────────────────────────────────────────────┐
│ 界面层 pulselab_ui（Qt Widgets / QSS / QPainter）             │
│  登录·注册·账户设置 → 主窗口/侧栏 → 六个真实工作页面             │
└───────────────────────────┬──────────────────────────────────┘
                            │ 调用服务；读取界面状态，不直接拼 SQL
┌───────────────────────────▼──────────────────────────────────┐
│ 业务服务层 pulselab_services（C++ 用例编排）                   │
│  认证与安全 │ 目录管理 │ 配置与冻结 │ 实时监测 │ 告警/历史/报告   │
└───────┬──────────────────┬───────────────────┬───────────────┘
        │ 使用              │ 驱动              │ 持久化
┌───────▼────────┐  ┌──────▼───────────┐  ┌────▼──────────────┐
│ pulselab_      │  │ pulselab_        │  │ pulselab_storage  │
│ processing     │  │ datasource       │  │ SQLite/迁移/仓储/备份│
│ 纯算法参考库    │  │ 模拟生成/合成回放 │  │                   │
└───────┬────────┘  └──────┬───────────┘  └────┬──────────────┘
        └──────────────────┴───────────────────┘
                           │ 共同使用
─────────────────────────  ▼  ────────────────────────────────────
                pulselab_domain：枚举、配置、值对象、约束
─────────────────────────────────────────────────────────────────
```

### 3.1 依赖与职责原则

- **`ui` 只做界面和交互**：收集输入、调用服务、展示服务返回结果；不在控件中拼 SQL，也不在页面中实现滤波/心率算法。
- **`services` 编排业务用例**：校验输入、控制事务边界、调用仓储/算法/数据源、返回面向界面的结果或错误说明。
- **`domain` 提供统一语言**：枚举、配置、快照、DTO 和范围校验；不依赖窗口、数据库或串口库。
- **`storage` 负责事实持久化**：连接、迁移、约束、事务、查询、备份；不包含界面。
- **`processing` 是不接触 UI/数据库/硬件的纯算法库**：同样输入、配置、版本产生同样结果。
- **`datasource` 屏蔽数据从哪来**：当前实现确定性的模拟源与合成回放源，未来真实串口源也应在这一边界接入。
- 核心业务服务统一放在 `pulselab_services` 静态库中，最终由 `PulseLab.exe` 链接；测试/工具则按需链接底层库，便于独立验证。

---

## 4. 功能模块与实现技术一览

下面按用户能感知的业务功能归类。每个功能模块可能横跨界面、服务和存储三层，但职责边界清晰。

| 序号 | 功能模块 | 主要代码/类 | 实现技术与职责 |
|---:|---|---|---|
| 1 | 应用入口与生命周期 | `src/main.cpp`、`ApplicationController` | C++/Qt 应用初始化、打开本地库、检测结构版本、装配服务与界面；**先认证、后进入工作台** |
| 2 | 本机账号与登录 | `AuthService`、`password_hasher`、`AccountRepository`、`LoginWindow` | 本地 SQLite 账号、PBKDF2-HMAC-SHA-256 加盐派生、角色入口、注册/登录状态反馈 |
| 3 | 账户设置与退出 | `AccountSettingsDialog`、`Sidebar` 左下账户按钮 | 原生弹窗/QTabBar/信号槽：修改昵称、校验当前密码后改密、可选本机手机号绑定、退出销毁工作台回登录 |
| 4 | 受测者与模拟设备目录 | `SubjectDeviceService`、`SubjectDevicePage`、`StorageRepository` | 表单/列表控件 + 服务层校验 + SQLite 参数化读写；教学假名、模拟设备登记/改名/停用/启用 |
| 5 | 采集配置与模拟数据源 | `AcquisitionConfig`、`AcquisitionService`、`DataSource`、`SimulatedDataSource`、`ReplaySource`、`ConnectionPage` | 配置范围校验、不可变版本快照、QTimer 合成源、严格 JSON 回放、内存级原始 ADC 预览 |
| 6 | 信号处理参考算法 | `SignalProcessor`（`pulselab_processing`） | 纯 C++ 因果滑动平均/中值、去趋势、心率估计、质量评估与无效原因；固定算法版本 |
| 7 | 实时监测与数据落库 | `MonitoringService`、`MonitoringWorkspace` | `QThread` 工作线程 + 独立 SQLite 写连接 + 线程安全展示快照；波形绘制、暂停/继续/停止、会话收尾 |
| 8 | 异常告警与确认 | `AlertService`、`AlertsWorkspace` | 版本化教学规则、严格越限 + 持续时间 + 冷却判定、告警事实不可改、确认追加留痕 |
| 9 | 历史趋势分析 | `HistoryService`、`HistoryWorkspace` | 参数化 SQL 时间范围/来源隔离查询、按桶聚合、明细分页、缺口展示、自绘趋势图 |
| 10 | 报告导出 | `ReportService`、`ReportWorkspace` | `QPdfWriter` + `QPainter` 原生 PDF；CSV 43 列；`QSaveFile` 原子写；导出审计记录 |
| 11 | 公共界面与主题 | `MainWindow`、`Sidebar`、`theme`、`widgets/` | QMainWindow/QStackedWidget 导航、卡片/标签/输入控件、QPainter 插画、QSS 主题、SVG 图标 |
| 12 | 开发、维护与验证工具 | `pulselab_db`、`pulselab_signal_reference`、`pulse_preview_capture`、`tests/`、`scripts/` | 数据库工具、确定性参考样例生成、真实控件捕获、Qt Test/CTest、PowerShell 构建脚本 |

---

## 5. 各模块的技术实现详解

### 5.1 应用入口、对象装配与页面导航

**代码位置：** `src/main.cpp`、`src/ui/application_controller.*`、`src/ui/main_window.*`

1. `main()` 创建 `QApplication`，设置应用名称/版本并应用原生主题。
2. 通过 `StorageLocations::fromEnvironment()` 计算本机数据目录（可用 `PULSELAB_DATA_DIR` 覆盖，便于测试/截图完全隔离）。
3. `Database::open()` 打开 SQLite，自动执行尚未应用的迁移并核验迁移历史；再创建 `AuthService`、`SubjectDeviceService` 等业务服务。
4. `ApplicationController` 持有 `LoginWindow` 生命周期。登录/注册成功后才创建 `MainWindow` 并注入所需服务，随后隐藏登录页；退出登录时关闭并销毁工作台与设置弹窗，再展示干净的登录界面。
5. `MainWindow` 用 `QStackedWidget` 承载六个工作页面，`Sidebar` 发出导航信号切换页面；采集等工作由服务对象保持，不因单纯切换页面而丢失。

**技术要点：** Qt 对象树/父子所有权管理资源；服务通过构造参数注入，不依赖全局单例或硬编码路径；界面切换和业务状态分离。

### 5.2 本机账号、登录与账户设置

**代码位置：** `src/services/auth_service.*`、`src/services/password_hasher.*`、`src/storage/account_repository.*`、`src/ui/login_window.*`、`src/ui/account_settings_dialog.*`

这是一个本地、离线、无默认账号的认证模块：

- **数据表**：`app_users` 保存 ID、规范化登录名、角色、盐、派生值、KDF 参数、启用状态、时间戳、昵称、可选手机号。
- **密码技术**：使用 **PBKDF2-HMAC-SHA-256**，默认 **210000 次迭代**；每份密码用 `QRandomGenerator::system()` 生成 16 字节随机盐，派生 32 字节结果；验证时执行同样派生并用恒定时间方式比较。数据库中不保存明文密码。
- **注册规则**：首次启动由用户创建第一个管理员；之后普通用户可自助注册，角色固定为普通用户，不能在注册接口中自提权限。登录名、密码长度和确认密码在服务层校验，重复/越权等有明确结果码。
- **登录流程**：登录窗口含 ID、密码以及下方“管理员登录”“用户登录”两个角色按钮；登录失败统一提示“ID或密码错误”，不暴露账号是否存在或究竟是密码/角色不匹配。只有角色匹配且账号启用时才可进入工作台。
- **账户设置**：工作台左下角的头像昵称按钮由 `Sidebar` 发出信号，`ApplicationController` 创建真实 `QDialog` 风格设置弹窗。弹窗包含昵称、登录密码、手机号三个页签：
  - 修改昵称后即时刷新头像文字、侧栏显示和弹窗资料；
  - 修改密码必须提供当前密码，校验通过后重算新盐/新派生值；
  - 手机号是**可选的本机资料绑定**，校验 11 位中国大陆手机号格式；不发送短信、不做运营商核验、不能代替 ID 登录，也不用于找回密码；
  - 退出登录返回登录页，不把上一个账号的资料或工作页面留给下一个用户。

**技术定位：** 原生登录/设置界面 + C++ 业务规则 + SQLite 参数化账号仓储 + 密码学纯函数实现，不使用 Web 登录或云端身份服务。

### 5.3 受测者与模拟设备目录

**代码位置：** `src/services/subject_device_service.*`、`src/storage/storage_repository.*` 中目录相关方法、`src/ui/pages/subject_device_directory.*`

管理的是**教学对象与软件内登记的模拟设备**，不是真实硬件连接列表：

- 受测者只保存教学假名和启用状态，不收集真实姓名、身份证号、病历或人脸。
- 模拟设备显示名可新增/编辑，系统生成 `SIM-XXXXXX` 编号并固定来源为 `SIMULATED`；界面每条记录都明示“模拟”，停用记录不删除、可重新启用，以保留历史引用。
- `SubjectDeviceService` 统一做空值、长度、控制字符、重名、对象是否存在等业务校验；`StorageRepository` 使用预编译/绑定参数的 SQL，不把用户输入拼进 SQL 语句。
- 列表和输入控件由 Qt Widgets 构成；新增、改名、停用/启用的有效结果落 SQLite 并重新查询显示，失败则保留原记录并给出说明。

### 5.4 存储引擎、迁移与备份恢复

**代码位置：** `src/storage/`、`db/0001~0004*.sql`、`db/db.qrc`、`src/storage/backup_service.*`

这是整个系统的数据可信基础。

#### 5.4.1 SQLite 访问技术

- 通过 Qt SQL 的 `QSqlDatabase`（驱动 `QSQLITE`）连接本地数据库；业务查询使用 `QSqlQuery` 绑定参数。
- 打开连接时配置：外键约束开启、WAL 日志、`synchronous=FULL`、`busy_timeout=5000`、`foreign_keys=ON` 等，且会验证设置实际生效。
- 写操作以 `BEGIN IMMEDIATE` 等显式事务提交/回滚；错误转换为统一存储错误，不吞掉失败。
- 线程隔离：每个线程使用自己创建的具名数据库连接，不把 `QSqlDatabase` 跨线程传递；实时监测写入线程独立连接。
- 结构与数据约束：`STRICT` 表、主外键、`CHECK` 范围/枚举约束、唯一索引、部分索引和触发器共同守住事实合法性。

#### 5.4.2 版本迁移

- 迁移脚本是内嵌到 Qt 资源的只追加 SQL 文件：`0001_initial_schema.sql`、`0002_local_accounts.sql`、`0003_account_profile.sql`、`0004_subject_directory_update.sql`。
- `migrations.cpp` 依版本读取目录，计算规范化脚本的 SHA-256 并登记到 `schema_migrations`；重复启动不重跑旧迁移，发现历史脚本被改/版本缺失会拒绝继续。
- 当前结构为文档所称 **数据库模式 v4**，共 15 张表（含 `schema_migrations` 元数据表；14 张由迁移 SQL 创建）。主要分为：
  - 基础/配置：`subjects`、`devices`、`config_snapshots`、`app_users`；
  - 会话与事实：`sessions`、`raw_samples`、`processed_samples`、`processed_results`、`acquisition_gaps`、`alerts`、`alert_acks`、`alert_rules`、`export_records`；
  - 预留：`calibration_records`（真实校准步骤 12 才写入）。

#### 5.4.3 一致性、不可变与备份

- 配置快照、告警规则使用不可改/只追加的版本策略；历史样本、处理结果和告警事实不被后续修改。
- 告警“确认处理”不是更新告警行，而是向 `alert_acks` 追加确认人、时间、备注；未确认时保持空值，不制造确认记录。
- 配置版本号分配与插入位于同一个即时事务中，避免并发取号冲突；失败回滚，不占号。
- `BackupService` 利用 SQLite `VACUUM INTO` 生成一致性备份，配合 `integrity_check`、`foreign_key_check` 和摘要/版本验证；恢复前校验目标并拒绝不安全覆盖。

### 5.5 采集配置、模拟数据源与回放

**代码位置：** `src/domain/acquisition_config.*`、`src/services/acquisition_service.*`、`src/datasource/*`、`src/ui/pages/connection_page.*`

#### 5.5.1 配置模型

- `domain::AcquisitionConfig` 是采样率、滤波方法/窗口、心率计算窗、上下限的唯一软件模型。
- 默认值/范围示例：采样率默认 **100 Hz**（25–250 Hz）；滤波支持不滤波、滑动平均、滑动中值（平均/中值窗口 3–51 奇数点，默认 5 点）；心率窗口默认 **8000 ms**（4000–30000 ms）；默认心率界限 **50–180 bpm**（各自范围及上下限差有校验）。
- `AcquisitionService::saveConfig()` 生成版本化快照并落 `config_snapshots`，重开应用可恢复最新版；会话启动时 `freeze()` 成独立内存副本，运行中保存新版本只影响下一次会话，旧结果仍对应旧版本。
- 参数同时规范化为 `filter_params_json`、`hr_params_json`，反序列化拒绝未知键、错误类型和越界值，避免“界面显示一套参数、数据库存另一套”。

#### 5.5.2 统一数据源技术

- `DataSource` 是 C++ 抽象基类（同时使用 Qt 信号/槽传递批次、状态、错误），隐藏数据产生方式。
- **`SimulatedDataSource`**：`QTimer` 驱动的确定性合成源，给定采样率、随机种子与场景即可复现；提供正常静息、心率偏快、接触不良、噪声、无信号、缺段等场景。输出是 **0–4095 的原始 ADC 整数值**，不是伪造的 mV 或真实生理测量。
- **`ReplaySource`**：解析 `pulselab.synthetic-replay` JSON（格式版本 1），严格检查采样率、样本数量上限、序号/时间单调性、ADC 范围、缺口先后关系；缺段保留为 `SourceGap`，不插值。回放永远保留 `origin=SIMULATED`，不能通过文件自称变成真实数据。
- **`ConnectionPage`（界面 2）**：C++/Qt 配置表单与实时监视。当前是步骤 05 的**内存预览**：可在界面中保存/恢复配置、启动/暂停/恢复/停止模拟源、查看原始 ADC 波形和计数，但不写入持久会话与原始样本；它与界面 3 的持久监测明确分开。

### 5.6 信号处理参考算法

**代码位置：** `src/processing/signal_processor.*`、`pulselab_signal_reference` 工具

- 实现语言为 **标准 C++17**，状态机式 `SignalProcessor`，只依赖领域配置模型和 Qt Core 的基础类型；不依赖数据库、界面、网络或硬件驱动。
- **滤波：** 支持 `NONE`、因果滑动平均（Moving Average）、因果滑动中值（Moving Median）；只利用当前及历史样本，不给未来样本补值。
- **窗口和预热：** 根据采样率与配置的毫秒窗口计算样本数；窗口未满输出 `CALCULATING`，不给出虚假 BPM。序号/时间跳变或显式缺口会丢弃不连续历史，重新积累满完整有效窗口后才可能恢复。
- **心率与质量：** 对滤波序列去趋势、识别脉搏峰、根据峰间期估计心率；同时评估交流幅度、噪声粗糙度、节律一致性、接触/饱和/无信号/弱信号/节拍不足等。质量等级分为 `GOOD`、`FAIR`、`POOR`、`UNACCEPTABLE` 等；不合格或无效时 BPM 字段为空并附原因，不用默认值凑数。
- **可追溯：** 每个结果携带原始/滤波数值、窗口首末原始序号和时间、冻结配置快照 ID/版本、算法版本 `PulseLab.PPG.Reference/1.0.0`。参数/阈值变更应发布新算法版本，不重释旧结果。
- 这是工程参考算法，不是临床算法或诊断依据；独立命令行工具用它生成可复算的合成样例验收文档。

### 5.7 实时监测、线程模型与持久化

**代码位置：** `src/services/monitoring_service.*`、`src/ui/pages/monitoring_alerts_workspaces.*`（界面 3）、`pulselab_ui` 中自绘波形控件

#### 5.7.1 架构与线程

- `MonitoringService` 继承 `QThread`。其 `run()` 在专用线程中拥有并驱动模拟/回放源、`SignalProcessor` 和**自己的 SQLite 连接**；GUI 不直接访问该连接。
- GUI 通过 `startMonitoring(MonitorRequest)` 提交启用的受测者、模拟设备、配置快照、场景/种子或回放路径；暂停、继续、停止通过原子标志请求。
- 工作线程对展示状态使用 `QMutex` 保护，发布按值拷贝的不可变 `MonitorSnapshot`（状态、会话、计数、最新 BPM/质量、有界波形点）；界面用定时器轮询快照并重绘，不阻塞工作线程。图形缓存有上限，数据库才是完整事实。
- 本模块的采集、处理、落库在同一个专用工作线程内顺序完成，避免在 GUI 线程执行算法和批量写库。

#### 5.7.2 一次会话做什么

1. 校验受测者/模拟设备/配置处于可用状态，冻结配置版本与当时启用的告警规则版本。
2. 写 `sessions` 会话记录；随后逐批接收合成源输出。
3. 原始 ADC 写入 `raw_samples`，滤波结果写 `processed_samples`，有效/无效窗口结果写 `processed_results`，缺口写 `acquisition_gaps`。
4. 同一流程评估教学告警规则，满足条件产生 `alerts`；无有效心率时不触发数值告警。
5. 写库成功后才更新对外展示；源或写库发生致命错误时记 `ABORTED`，主动停止记 `INTERRUPTED`，都写结束时间，不能显示“仍正常记录”或写不合法的状态字符串。
6. 正常完成后会话为 `COMPLETED`；主动停止为 `INTERRUPTED`。界面可以显示“已停止”，但持久化枚举保持规范语义。

#### 5.7.3 断流与恢复技术

- 服务发现新样本停滞（500 ms 阈值）时立刻清空界面 BPM、质量与告警提示，通知处理器缺口并复位告警持续时间；不沿用旧心率。
- 恢复后必须重新得到新的完整连续有效窗并达到质量要求，才重新显示心率与评估告警；缺号保持缺失，不补零/不插值。
- 波形由 `QPainter` 自定义绘制：原始 ADC 与滤波后的序列同图对比，按来源标识 `SIMULATED`；界面同时显示已入库原始、滤波、结果和告警数量，让“看到了什么”与“实际存了什么”可核对。

### 5.8 告警规则、触发与人工确认

**代码位置：** `src/services/monitoring_analytics.*` 中 `AlertService`、`src/ui/pages/monitoring_alerts_workspaces.*`（界面 4）

- **规则技术：** `alert_rules` 保存上下限、最小连续持续时间、冷却时间、启用状态、版本号和备注；每次保存生成新版本，旧版本及历史上触发事实不更新。
- **判定算法：** 仅对有效心率读数进行比较；必须**严格大于上限或严格小于下限**，等于界限不算越限；达到连续持续时间才触发；触发后到冷却结束前不重复产生同一类告警。未配置/未启用规则时不做判定，不使用内置诊断阈值。
- **事实记录：** `alerts` 固定保存触发时刻、规则版本、实际阈值、实测 BPM、测量质量、关联结果/受测者/设备/会话。通过应用规则时保留可追溯引用。
- **确认：** `AlertService::acknowledge()` 追加 `alert_acks`；数据库约束与不可变触发器保证告警事实本身不被改写。已经确认的记录不会被再次改写，确认人、时间、备注独立保留。
- 界面使用 Qt 表格显示待确认/全部/已确认状态，提供规则编辑表单和确认按钮；全部走服务事务。

### 5.9 历史查询、聚合与趋势图

**代码位置：** `src/services/monitoring_analytics.*` 中 `HistoryService`、`src/ui/pages/operations_workspaces.*`（界面 5）

- **查询输入：** 时间范围（界面按本地时间显示，内部转为 UTC 毫秒 `[start,end)` 半开区间）、来源（模拟/真实隔离）、受测者、设备、会话、聚合桶宽（如 1 秒/1 分钟）等。
- **查询技术：** 使用参数绑定 SQL 从 SQLite 的 `processed_results`、`processed_samples`、原始窗口等表中取数，聚合均值、最小/最大、有效数、质量计数；不是从界面缓存“估算”统计。分页装载明细，控制大结果集调用量。
- **统计口径：** 只统计有效心率计算平均值/范围，无效结果显示状态与原因不参与有效心率均值；查询半开边界避免重复或漏计；缺口单独读取和显示，不画成正常点；结果中同时统计总/有效以及复核重算计数。
- **界面呈现：** 上方卡片显示有效结果数、平均心率、最小–最大、质量与等级计数；下方自绘 `QPainter` 趋势折线/桶均值点，以及可滚动明细表；无数据/范围过大等以明确空态或错误提示呈现。

### 5.10 PDF / CSV 报告导出

**代码位置：** `src/services/monitoring_analytics.*` 中 `ReportService`、`src/ui/pages/operations_workspaces.*`（界面 6）

- **PDF：** 使用 `QPdfWriter` 创建 PDF 文件，`QPainter` 原生绘制中文标题、筛选条件、汇总、告警/确认、版本和缺口等；不依赖浏览器打印或第三方 PDF 服务。
- **CSV：** 输出带 UTF-8 BOM 的 UTF-8 文本，共 **43 列**；根据行类型 `RAW`、`PROCESSED`、`RESULT`、`GAP` 使用同一表头的对应字段语义。结果行补齐设备号、采集/接收/处理时间、起止原始窗口、配置快照与算法版本等；缺失的真实固件/协议版本用“未提供（SIMULATED 模拟数据）”明确占位，不编造。
- **一致性：** PDF 与 CSV 共用同一过滤条件和服务查询口径，并保存导出记录（操作者昵称、时间、范围、格式、路径、结果）到 `export_records` 审计。
- **原子写：** 先写临时文件再原子替换目标，失败不会留下半份文件；文件名/目标路径和导出成功或失败均有结果返回。

### 5.11 公共界面层：主题、控件与自绘

**代码位置：** `src/ui/theme.*`、`src/ui/widgets/*`、`resources/theme/theme.qss`、`resources/icons/`

- **窗口/导航：** `QMainWindow`、`QStackedWidget`、自定义 `Sidebar`/`PageHeader`/`UiKit` 卡片按钮构成工作台；侧栏底部嵌入账户设置入口，六页名称与顺序固定。
- **输入控件：** 登录名/密码 `QLineEdit`、数字参数 `QSpinBox`/`QDoubleSpinBox`、选项 `QComboBox`、状态筛选与表格 `QTableWidget`、标签页 `QTabBar`、弹窗 `QDialog` 等均为 Qt Widgets，界面适配 QSS 主题。
- **图形：** `visual_widgets.*` 和步骤 07–11 专用控件使用 `QPainter` 绘制圆环、波形、趋势线、报告主视觉；没有使用 Web 图表库或浏览器渲染。
- **资源：** 样式表、图标和合成回放文件通过 `.qrc` 嵌入二进制，程序不依赖工作目录中散落的网页资源。
- **验证工具：** `pulse_preview_capture` 是独立 Qt 程序，在临时数据根中创建演示账号/规则并驱动真实控件运行，再 `grab()` 输出十张 PNG；它不是应用的一部分，不会把演示数据写入默认库。

### 5.12 命令行工具、测试与构建组织

**代码位置：** `src/tools/pulselab_db.cpp`、`tools/signal_reference.cpp`、`tests/`、`scripts/`、`CMakeLists.txt`

| 工具/目标 | 类型 | 技术作用 |
|---|---|---|
| `PulseLab.exe` | 最终桌面应用 | 链接 UI + 服务层，Windows GUI 程序，实际启动入口 |
| `pulselab_db` | CLI 工具 | 链接存储层，查看/管理本地数据库结构、迁移、备份等运维能力（开发验收用） |
| `pulselab_signal_reference` | CLI 样例生成器 | 链接处理库与模拟源，按固定种子生成可复算合成信号和结果 JSON，给算法验收作参考 |
| `pulse_preview_capture` | 独立验证工具 | 链接 UI/服务层，在隔离临时库上驱动真实控件并输出预览 PNG/导出文件；不链接进应用 |
| `tst_ui_smoke`、`tst_auth`、`tst_directory`、`tst_acquisition`、`tst_processing`、`tst_storage` | Qt Test 可执行文件 | 用 Qt Test 断言并通过 CTest 统一注册；离屏可运行。六套既有回归近期复跑 6/6 通过 |
| `scripts/pulselab.ps1`、`scripts/*.cmd` | 开发自动化 | configure/build/run/test/capture；按预设调用 CMake/MSBuild，属于维护脚本 |

**构建细节：**

- CMake 将业务代码构建成 `pulselab_domain`、`pulselab_storage`、`pulselab_datasource`、`pulselab_processing`、`pulselab_services`、`pulselab_ui` 六个静态库，再链接最终程序和测试，避免循环依赖并允许分层验证。
- CMake Presets 定义 Windows x64 的 `windows`、`windows-release/debug` 配置，生成器实际为 Visual Studio 18 2026；Release 输出在 `build/windows/bin/Release/`。
- 中文源码路径下，MSBuild 的自动 MOC 在部分带 `Q_OBJECT` 的目标上失败，因此 `pulselab_datasource`、`pulselab_ui` 及若干测试使用随源码维护的**手生成 MOC 文件**并关闭 AUTOMOC。修改相应带 `Q_OBJECT` 的头文件时需重新生成 MOC，而不是绕过 Qt 元对象系统。
- 大部分源码采用 `.h/.cpp` 和命名空间 `pulselab::domain/storage/datasource/processing/services/ui`，信号槽和元对象由 Qt MOC 完成。

---

## 6. 从技术角度串起一次完整的使用流程

以“普通用户登录后完成一轮合成监测并导出报告”为例：

1. **打开程序**：`main` 用 Qt SQL 打开本地 SQLite → 自动检验/应用迁移 → `ApplicationController` 显示 `LoginWindow`。
2. **登录**：`LoginWindow` 收集 ID/密码与角色 → `AuthService` 从 `AccountRepository` 取账号、做 PBKDF2 派生和恒定时间比较 → 成功后控制器创建并注入 `MainWindow` 与各服务工作区。
3. **准备教学对象**：界面 1 通过 `SubjectDeviceService` 新增教学假名/模拟设备 → 仓储在事务中写 `subjects`、`devices`，返回并刷新列表。
4. **准备配置与规则**：界面 2 或 3 通过 `AcquisitionService` 保存配置快照；界面 4 的 `AlertService` 保存并启用规则版本。
5. **开始监测**：界面 3 收集当前启用项和场景，提交 `MonitorRequest` → `MonitoringService` 在工作线程中启动模拟源并冻结当前配置/规则版本；`SignalProcessor` 因果滤波、计算心率和质量。
6. **事实落库与显示**：工作线程用独立 SQLite 连接提交原始/滤波/结果/缺口/告警，成功后用线程安全的 `MonitorSnapshot` 供界面轮询；界面 3 用 `QPainter` 绘制双波形和实际计算的 BPM 等数值。500 ms 无新样本会清空旧值并等待新窗预热。
7. **告警确认**：若规则上限低于持续有效心率，达到最小持续时间后产生一条高心率教学提示；界面 4 显示记录，操作者点“确认处理”时 `AlertService` 只追加确认行，原告警不变。
8. **回看**：界面 5 的 `HistoryService` 在 SQLite 中按 UTC 毫秒范围和桶宽聚合；有效记录进入统计/趋势线，缺口单列，明细可追溯算法版本与原始窗口。
9. **导出**：界面 6 的 `ReportService` 同一口径取数，生成原生 PDF 或 43 列 CSV，经 `QSaveFile` 落盘并在 `export_records` 留痕；页面显示真实导出结果。

这条链路中，**C++ 负责业务与性能，Qt Widgets 负责可交互原生界面，QPainter 负责图形和 PDF，SQLite 负责可信事实，QThread 负责不卡界面的采集处理，测试和隔离工具负责可重复验证**。

---

## 7. 当前实现边界

| 已经实现并验证（无硬件） | 尚未实现/不属于当前软件范围 |
|---|---|
| 本机管理员/用户注册登录、资料设置、退出；SQLite 模式 v4 | 云账号、短信/邮箱验证、扫码、手机号登录、远程找回密码、管理员用户管理后台 |
| 教学假名、模拟设备登记/改名/停用启用 | 检测真实设备到货、真实串口枚举、固件烧录、在线心跳、真实硬件连接状态 |
| 合成 ADC 发生、严格 JSON 合成回放、参数快照冻结 | 将 ESP32 原始字节帧解析成数据库样本；真实协议接入、握手兼容确认、硬件联调 |
| 滑动平均/中值、去趋势、心率估计、质量评估、无效原因 | 临床级精度验证、医疗诊断、任何治疗建议、机器学习模型 |
| 合成监测会话写入 SQLite、告警规则与确认、历史趋势、PDF/CSV | 真实人体测量数据、真实校准记录、长期大规模临床数据、网络/云端同步 |
| 桌面 Windows x64 Release 构建与六套自动回归 | 跨平台打包、安装器签名、移动端 App、服务器端、Web 前端 |

当前硬件目录下的固件/协议/校准材料是 A 侧独立工作稿（尚未冻结、未接入）；桌面软件需要真实硬件协议最终确认后，才在步骤 12 增加真实串口数据源与校准联调。在此之前，所有合成数据始终带 `SIMULATED` 来源，界面与导出都不将其冒充真实测量。

---

## 8. 相关文档索引

- [项目 README](../README.md)：构建、启动、目录与最新实测基线。
- [软件架构、数据语义与边界设计](architecture.md)：分层依赖、线程与消息、时间/来源/版本语义。
- [数据字典（SQLite v4）](data-dictionary.md)：表、字段、约束与业务不变量。
- [本地账号注册、登录与账户设置](authentication.md)：账号模块的安全与界面细节。
- [受测者与模拟设备目录](subject-device-directory.md)、[配置、模拟数据源与合成回放](synthetic-acquisition.md)、[信号处理参考算法与验收](signal-processing.md)。
- [步骤 07–11 工作流与验收修复](monitoring-workflow.md)：实时监测、告警、历史、报告与 2026-12-28 回归修复记录。
- [需求追踪表](requirements-traceability.md)：每条需求对应的实现与证据。
