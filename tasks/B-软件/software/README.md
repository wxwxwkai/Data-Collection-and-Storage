# 脉迹 PulseLab · C++/Qt 桌面软件

教学脉搏监测项目的原生桌面客户端。软件基线是 **C++17 + Qt 6 Widgets + CMake**，数据库是本地 SQLite；不使用 Web、HTML 视图、QWebEngine 或 Python 运行时。

## ESP32 实板联调（Windows）

在原程序的实时脉搏监测页选择「实板 · PLS00001」。也可启动独立的 PulseLabHardware 教学工作台，使用同一批页面与服务，教学数据库与登录库隔离。详见[实板操作与验证](docs/esp32-live.md)。

## 原无硬件阶段记录

> 当时按照《[软件任务卡](../任务卡.md)》`B-SW-v1.0` 完成了**步骤 01–11 的全部无硬件功能**：原生 C++/Qt 登录与本机账号、受测者与模拟设备目录、版本配置快照/合成源与回放、可配置信号处理，以及**实时监测入库、教学阈值告警与确认、历史趋势和 PDF/CSV 报告导出**。`PulseLab.exe` 启动先显示登录页；成功进入同一工作区后，界面 3 用真实 `PulseLab.PPG.Reference/1.0.0` 处理固定种子合成 ADC，实时显示原始/滤波波形、心率、质量与累计条数，并将处理结果、会话和告警落库；界面 4 可保存新规则版本、查看不可变告警并确认处理；界面 5 从 SQLite 查询、按时间桶聚合与列出明细；界面 6 导出原生 PDF 或 UTF-8 BOM CSV 并保留审计记录。界面 1、2 的目录和配置快照继续工作，账号仍支持修改昵称/密码、绑定本机手机号和退出登录。该阶段未接入 ESP32；告警仅教学提示，不是医疗诊断。步骤 07–11 复用模式 v4，没有新增迁移或新的测试用例。**2026-12-28 已按 A 的验收问题清单修复 SW-DEF-0001～0006，并保留原软件、无新增测试用例**；修复口径与只读复核见 [步骤07–11工作流与验收修复](docs/monitoring-workflow.md)。

## 启动后先做什么

首次启动且本地没有管理员时，先点击登录卡底部的“注册管理员账号”，填写 ID、密码和确认密码创建首位管理员；之后底部入口为“注册用户账号”，可以注册普通用户。在登录卡输入 ID 与密码，**左下“管理员登录”**供管理员使用，**右下“用户登录”**供普通用户使用，二者不能混用。验证成功才进入工作台；任何登录失败统一显示“ID或密码错误”并清空密码。注册和登录均无需手机号。

- 账号 ID：3–32 位 ASCII 字母、数字、下划线、点或短横线，不区分大小写判重；ID 不是受测者的教学假名。屏幕显示昵称，不把登录 ID 当作可随意改动的姓名。
- 密码：8–128 位，两次输入相同。只存随机盐和 PBKDF2-HMAC-SHA256（210000 次迭代）派生值，不保存明文。没有默认密码、不发短信、不访问网络。
- **账户设置**：登录后的左下角头像昵称按钮打开原生弹窗。昵称页可改 1–24 个 Unicode 字符的显示昵称，保存后侧栏即时刷新；密码页验证当前密码，新密码 8–128 位且不得与旧密码相同，成功后旧密码失效并重新加盐派生；手机号页可填写或更换一个 11 位大陆手机号，唯一约束保证一号只能绑定一个本机账号，改绑即释放旧号。手机号仅为本机可选资料，不发送验证码，不用于登录或找回密码；未绑定时可留空。左侧底部“退出登录”关闭工作台和弹窗，返回干净的登录页。
- **受测者与模拟设备目录**：在界面 1 可新增教学假名、改名、停用/重新启用受测者；可登记、改名、停用/重新启用模拟设备。每一条设备记录醒目标注 `SIMULATED` 并带 `SIM-XXXXXX` 编号，不冒充真实硬件；真实硬件当前只有“未接入”边界，没有串口连接或伪造在线。所有有效操作从 SQLite 回读，重开程序仍在；停用只是保留记录并禁止后续选用，不删历史。
- **配置、模拟源与合成回放（界面 2）**：可配置采样率、滤波方法/窗口、心率窗口与上下限，恢复默认或保存为新的不可变配置版本；重开后读回最新版本。开始采集时固化当前版本为会话冻结快照，运行中再保存只产生下一版本，不重新解释本次数据。可选择固定种子的实时合成生成（六种场景）或严格校验的合成回放，进行开始、暂停/继续、停止，查看原始 ADC 整数、计数、缺口和 `SIMULATED` 状态。真实串口与硬件校准只显示“待 A 协议与校准文档，尚未实现”；界面 2 不打开串口、不写原始样本、不产生仿真临床结论。
- 详细流程、职责、安全行为和实测证据见 **[本地账号注册、登录与账户设置](docs/authentication.md)**、**[受测者与模拟设备目录](docs/subject-device-directory.md)** 与 **[配置、模拟数据源与合成回放](docs/synthetic-acquisition.md)**。

![原生 Qt 登录界面](docs/previews/00-login.png)

## 当前界面

| 顺序 | 原生 Qt Widgets 界面 | 当前性质 | 预览 |
|---:|---|---|---|
| 00 | 本地账号登录 | 真实启动入口，账号校验与本地数据库 | [00-login.png](docs/previews/00-login.png) |
| 01 | 受测者与设备管理 | **步骤 04 真实目录**，新增/改名/停用/启用持久化 | [01-subject-devices.png](docs/previews/01-subject-devices.png) |
| 02 | 连接与校准 | **步骤 05 真实无硬件工作区**：配置快照、固化版本、合成生成/回放、暂停/停止与波形；真实串口和校准待步骤 12 | [02-connection-calibration.png](docs/previews/02-connection-calibration.png) |
| 03 | 实时脉搏监测 | **步骤 07 真实工作台**：真实参考算法、原始/滤波双波形、固化的配置/规则版本、监控线程写入 SQLite；断流清空旧读数并按新窗恢复 | [03-monitoring.png](docs/previews/03-monitoring.png) |
| 04 | 异常告警 | **步骤 08 真实工作台**：教学阈值规则版本化保存、严格越限且持续触发、不可变告警记录与独立确认处理 | [04-alerts.png](docs/previews/04-alerts.png) |
| 05 | 历史趋势分析 | **步骤 09 真实工作台**：SQLite 有效结果查询、UTC 半开范围与来源隔离、按桶统计趋势与明细，缺口不补零 | [05-history.png](docs/previews/05-history.png) |
| 06 | 报告导出 | **步骤 10 真实工作台**：Qt 原生 PDF/43 列 CSV，一致筛选口径、原子落盘和导出审计 | [06-report.png](docs/previews/06-report.png) |
| 07 | 账户设置：昵称 | 真实原生弹窗 | [07-account-settings.png](docs/previews/07-account-settings.png) |
| 08 | 账户设置：登录密码 | 真实原生弹窗 | [08-account-password.png](docs/previews/08-account-password.png) |
| 09 | 账户设置：手机号 | 真实原生弹窗 | [09-account-phone.png](docs/previews/09-account-phone.png) |

所有预览由真实 Qt `LoginWindow`、`AccountSettingsDialog`、`MainWindow` 及页面控件渲染，不是网页截图或设计稿。登录成功前工作台与预览内容不可见。`docs/previews` 是截图目录名；界面 01–06 都是真实工作台：`SubjectDevicePage` 读取实际目录，`ConnectionPage` 配置合成源/回放，界面 03 的监测线程处理合成流并入库，界面 04 读取规则/告警及确认记录，界面 05 查询 SQLite 结果并按桶绘图，界面 06 导出并列出本次实际生成的 PDF/CSV。捕获脚本只在临时 SQLite 中创建一次性演示账号、3 个演示假名、2 台模拟设备（各有一个停用状态），随后真实保存并启用规则 v1、运行 `NORMAL_FAST` 合成流直到有效心率/告警出现，暂停并结束、查询历史、导出 PDF 和 CSV 后再保存截图。图中的 `preview_user`、`小艾同学`、`138****8000`、`教学受试者甲/乙/丙`、`模拟脉搏采集器 A/B`、`SIM-…` 及所有读数都不是默认资料、预置测量或真实硬件数据。

## 环境与实测基线

| 项目 | 实测值 |
|---|---|
| 系统 | Windows 11 x64 |
| 编译器 | MSVC 19.52.37032.0（Visual Studio 18 2026，x64） |
| 语言 / 框架 | C++17、Qt 6.8.3 `msvc2022_64`（Core、Gui、Widgets、Svg、Sql、PrintSupport、Test） |
| CMake 生成器 | Visual Studio 18 2026，含 CMake 工具 |
| SQLite（Qt 驱动运行时探测） | 3.49.1 |

工程不查找或链接 Qt Network、WebEngine、WebView 或 QML；没有 Python/PySide6 应用、依赖清单、测试或启动路径。密码派生只用 Qt Core 自带密码散列类，界面均为 Widgets + QSS/QPainter。

### 准备 Qt

当前工作目录已放置供本机验证的 Qt 6.8.3；它与构建输出、工具目录一起被忽略，不进入版本库。换机器时安装 Qt 6.8 MSVC 2022 64-bit（含上述模块），然后在执行构建脚本的同一个命令窗口设置根目录：

```cmd
set "PULSELAB_QT_DIR=C:\Qt\6.8.3\msvc2022_64"
```

脚本默认找 `software\.qt\6.8.3\msvc2022_64`。若 Visual Studio 的 CMake 不在 PATH，可设置 `PULSELAB_CMAKE` 为完整 `cmake.exe` 路径。配置、构建、运行、测试不下载包、不访问网络，也不调用 Python；只是本地 C++/Qt。

## 构建、运行与测试

以下命令在 `software` 目录的 Windows 命令提示符执行。`.cmd` 入口调用 PowerShell 脚本，只为子进程配置 Qt 的 `bin` 和 `plugins`，不改系统环境变量。

```cmd
REM 配置已有/新的 build\windows 构建树
scripts\configure.cmd

REM Release 默认；生成 PulseLab、测试/管理/捕获工具
scripts\build.cmd
scripts\build.cmd -Configuration Debug

REM 启动真正的登录窗口；成功登录后进入工作台
scripts\run.cmd

REM 构建并运行全部六套 Qt Test，使用 Qt offscreen
scripts\test.cmd

REM 重新捕获登录页、账户设置三页及六个主窗口页面为 PNG（含运行中的界面 2、3和实际导出后的 04–06）
scripts\capture.cmd
```

`build.cmd -Clean` 向 CMake 传 `--clean-first`。要彻底重建时先关闭 PulseLab，再删除被忽略的 `build\windows` 并运行 `scripts\configure.cmd`。预设 `windows`、`windows-release`、`windows-debug` 使用 `CMAKE_BUILD_PARALLEL_LEVEL=1` 避开本机 MSVC 18 单目标预设的静默失败；`test.cmd` 当前实际构建 `tst_ui_smoke`、`tst_auth`、`tst_directory`、`tst_acquisition`、`tst_processing`、`tst_storage` 六个目标后运行 CTest。

默认 Release 输出在 `build/windows/bin/Release`：

- `PulseLab.exe`：桌面应用，启动先显示登录页；需要 Qt 运行库，开发时用 `scripts\run.cmd`。
- `tst_ui_smoke.exe`、`tst_auth.exe`、`tst_directory.exe`、`tst_acquisition.exe`、`tst_processing.exe`、`tst_storage.exe`：六套测试可执行文件。
- `pulselab_db.exe`：步骤 03 本地存储管理命令。
- `pulselab_signal_reference.exe`：步骤 06 独立样例工具，对真实参考库运行六种默认合成场景并写 JSON；不链接进 `PulseLab.exe`。
- `pulse_preview_capture.exe`：只用于开发捕获预览/截图，不链接进应用。

直接双击开发目录的 exe 可能找不到 Qt DLL；开发用脚本，分发需另行 `windeployqt`。当前交付是源码工程和开发运行入口，不是独立安装包。

### 本地数据位置

应用不提供远程账号服务。启动时打开 `StorageLocations::fromEnvironment()` 的本地 SQLite 数据库，并自动应用内嵌迁移；当前模式版本为 **4**。数据根目录优先级：显式 `PULSELAB_DATA_DIR` 环境变量（管理命令还可显式 `--data-root`）→ 默认 Qt `AppLocalDataLocation/PulseLab`。根目录下派生 `db/pulselab.sqlite3`、`backups/`、`exports/`、`attachments/`。

例如在命令提示符中启动独立教学数据目录：

```cmd
set "PULSELAB_DATA_DIR=C:\PulseLabData"
scripts\run.cmd
```

若数据库打不开或迁移失败，主程序显示错误并退出，不会绕过登录或伪造成功。要重新体验“首次创建管理员”或从空目录演示步骤 04，应先备份并确认目录，使用新的独立测试数据根目录，而不是直接删除已有正式教学数据。默认业务库不随仓库分发。

## 存储、备份与恢复

当前是 SQLite **模式 v4**：15 张 `STRICT` 表（含模式版本表与 `app_users`）、17 个显式索引、4 个内嵌迁移，资源文件为 `db/0001_initial_schema.sql`、`db/0002_local_accounts.sql`、`db/0003_account_profile.sql` 与 `db/0004_subject_directory_update.sql`。v1/v2/v3 旧库启动时只追加缺失迁移，不重写已交付迁移，不删业务数据。v4 不新增表或索引，仅重建 `subjects` 更新守卫：允许修正教学假名、切换启用状态及更新时间，继续锁定主键/创建时间并禁止删除受测者；`devices` 的更新守卫继续只允许显示名、启用状态及更新时间，设备号、来源和创建时间不可改。步骤 05 复用已有的 `config_snapshots`：服务校验后按版本追加，已有版本的整表禁改删触发器仍生效；没有新增表、索引或迁移。详细字段见 **[SQLite 数据字典](docs/data-dictionary.md)**，迁移/约束/事务/备份历史验收见 **[存储层实现与验收记录](docs/storage.md)**（该记录保留步骤 03 当时 v1 的历史测试事实，后增 v2–v4 以本文、数据字典、认证、目录和模拟采集文档为准）。

`pulselab_db.exe` 仍提供 `init`、`info`、`backup`、`validate-backup`、`restore-backup`，退出码 0 成功、1 用法错误、2 存储/校验错误：

```cmd
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\demo\live-root init
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\demo\live-root info
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\demo\live-root backup build\windows\demo\backup
build\windows\bin\Release\pulselab_db.exe validate-backup build\windows\demo\backup\<文件名>.sqlite3
build\windows\bin\Release\pulselab_db.exe restore-backup build\windows\demo\backup\<文件名>.sqlite3 build\windows\demo\restored-root
build\windows\bin\Release\pulselab_db.exe --data-root build\windows\demo\restored-root info
```

若直接运行 exe 找不到 Qt DLL，用脚本配置的环境或按上一节准备 Qt。一致性备份用 SQLite `VACUUM INTO`，伴随 `.json` 清单记录 SHA-256、文件大小、模式版本、**15 张表行数**；正式备份应把同名 `.sqlite3` 与 `.json` 一并保存。`validate-backup` 只读检查完整性/外键/模式/摘要，恢复只接受不存在或空的新根目录，不覆盖现有库。账号表、受测者与模拟设备记录也参与备份与恢复；密码仍仅为加盐派生值，本机手机号是明文可选账号资料。

## 工程分层

| 模块 / 目标 | 位置 | 当前职责 |
|---|---|---|
| `PulseLab` | `src/main.cpp` | 桌面进程入口：打开本地库、应用原生主题、校验存储、创建目录服务并启动认证/登录窗口 |
| `pulselab_ui` | `src/ui/` | 原生登录/账户设置/主窗口；真实 `SubjectDevicePage`、`ConnectionPage`，以及步骤07–11在 `pages/monitoring_alerts_workspaces.cpp`、`pages/operations_workspaces.cpp` 的实时监测、告警、历史、报告页面与原生 `QPainter` 曲线 |
| `pulselab_services` | `src/services/` | `AuthService`/PBKDF2、`SubjectDeviceService`、`AcquisitionService`；步骤07–11 `MonitoringService`（真实处理、落库、告警判定与恢复）、`MonitoringAnalytics`（规则版本、确认、查询聚合、CSV/PDF 报告） |
| `pulselab_storage` | `src/storage/`、`db/`、`src/tools/` | SQLite 迁移/校验、参数化 `StorageRepository`（含同事务分配版本并追加快照）、`AccountRepository`、`BackupService`、`pulselab_db` |
| `pulselab_domain` | `src/domain/` | 命名空间/模块类型边界；步骤05 `AcquisitionConfig` 模型、滤波枚举、默认值/约束校验与存储字段转换 |
| `pulselab_datasource` | `src/datasource/` | 步骤05统一 `IDataSource`、`SimulatedDataSource`（六种固定种子场景）、`ReplaySource`（合成 JSON 回放）；无真实串口源，不解析 ESP32 协议 |
| `pulselab_processing` | `src/processing/` | 步骤06独立参考算法 `PulseLab.PPG.Reference/1.0.0`：因果滑动平均/中值、去趋势、心率估计、信号质量与原因、预热/缺段恢复、原始窗口与冻结上下文元数据；不依赖 Qt Widgets、SQLite 或硬件 |
| `tst_ui_smoke` | `tests/tst_ui_smoke.*` | 原有六页窗口冒烟、原生无 Web、无伪造数据 |
| `tst_auth` | `tests/tst_auth.*` | 账号增补测试：PBKDF2、v1升级、v2→v3回填、注册、加盐/非明文、认证角色、登录界面与控制器；本人昵称/密码/手机号校验与持久化、设置三页、侧栏刷新、退出重登 |
| `tst_directory` | `tests/tst_directory.cpp` | 步骤04两段集成测试：真实 SQLite 服务校验/新增/改名/停用启用/重开；真实 `SubjectDevicePage` 点击输入、错误提示、编辑取消、持久化、模拟来源标记、长文本/计数/滚动与重开 |
| `tst_acquisition` | `tests/tst_acquisition.*` | 步骤05八项 Qt Test：配置校验与JSON存储往返、快照版本/重开/不可变、六场景固定种子重复性、采样率/暂停/队列限流/缺段、回放严格校验与合成来源隔离、真实连接页保存/固化/新版本/暂停停止与硬件待办提示 |
| `tst_processing` | `tests/tst_processing.*` | 步骤06十项业务 Qt Test（直接运行含 init/cleanup 共12 passed）：滤波因果口径/偶奇窗口/元数据、预热无 BPM、正常/噪声/接触/无信号/饱和/缺段、配置范围不可绕过、30/240 bpm 与 25/250 Hz 边界误差、缺口/时间跳变/重置/确定性 |
| `tst_storage` | `tests/tst_storage.*` | 存储测试：迁移/幂等/摘要、路径/pragma/索引计划、仓储往返、拒绝非法事实、批次回滚、告警确认追加、备份恢复隔离、篡改/目标拒绝；适配模式 v4、目录更新及配置快照语义 |
| `pulselab_signal_reference` | `tools/signal_reference.cpp` | 步骤06固定合成样例生成器：调用真实处理库，输出样本/配置/算法版本/逐场景最终结果到 `docs/samples/signal-processing-reference.json` |
| `pulse_preview_capture` | `tests/preview_capture.cpp` | 独立开发/验收工具：在可清理的临时根准备演示数据，实际保存规则、运行合成快速心率并等待告警/结果落库，执行趋势查询及 PDF/CSV 导出，校验 PDF 头和 CSV 43 列对齐后保存十张真实 Qt 控件截图；不链接进应用 |

中文源码路径下本机 AUTOMOC 对该工程的 `Q_OBJECT` 目标失败，因此 `pulselab_datasource`、`pulselab_ui`、`tst_ui_smoke`、`tst_auth`、`tst_acquisition` 关闭 AUTOMOC 并维护手工生成 MOC；修改这些目标带 `Q_OBJECT` 的头文件后必须重新生成相应 MOC。`tst_storage` 与 `tst_directory` 不定义 `Q_OBJECT`，也保持 `AUTOMOC OFF` 的普通 C++/Qt 编译。这仍是纯 C++/Qt 原生构建，不引入外部代码生成运行时或脚本依赖。

## 历史验证记录（步骤 06 收尾时实测；步骤 07–11 增补见下一节）

| 验证 | 实际结果 |
|---|---|
| `scripts\build.cmd` | 最终 Release 全目标成功，`pulselab_ui`、`pulselab_services`、`pulselab_datasource`、`pulselab_processing`、`PulseLab.exe`、`pulselab_db`、`pulselab_signal_reference`、六套测试及捕获工具均更新/链接 |
| `scripts\test.cmd` | 最终复跑 CTest **6/6 Passed**：`pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_acquisition`、`pulse_processing`、`pulse_storage`，零失败；六套均在 Qt offscreen 下真实执行。本次实测耗时约 2.35 / 26.43 / 0.92 / 13.27 / 0.23 / 0.60 秒，总 44.03 秒 |
| `tst_processing` | Qt Test **12 passed, 0 failed, 0 skipped**（含 init/cleanup，10 个业务测试方法）：参考滤波/窗口/配置/版本；预热/缺段/接触失败/饱和/噪声/无信号/峰不足；正常合成72±1和较快112±1.5；30/240 bpm及25/250 Hz边界误差≤2；配置限制不可绕过；同输入确定输出、改上下文会改变解释 |
| `tst_acquisition` | Qt Test **8 passed, 0 failed, 0 skipped**（含 init/cleanup，6 个业务测试方法）：界内/越界/非法组合、JSON 形状和未知键；v1→v2 新版本、重开恢复最新、数据库禁改删旧版、临时触发器注入插入失败后整事务回滚/最新仍 v2/随后成功版本为 v3 不跳号；六场景同种子同值及异种子差异；25/50/100 Hz 样本时间间隔、暂停/继续、停止/错误状态、无信号、噪声、接触不良、显式缺段；合成回放同源、暂停恢复、文件错误、冒充真实拒绝；真实 `ConnectionPage` 配置保存/恢复/固化/运行中保存新版本只改提示/暂停继续停止/来源标识及 A 硬件待办提示 |
| `tst_directory` / `tst_auth` / `tst_storage` | 既有步骤 02–04 自动证据全部保留并通过最终六套回归：真实目录页面操作与重开、账号注册登录/账户设置/退出重登、存储迁移/约束/事务/备份恢复均未回退 |
| `pulselab_signal_reference.exe` | 实际生成 `docs/samples/signal-processing-reference.json`（11587 字节）：默认100Hz/移动平均5/800样本/种子20261225；NORMAL_REST 800处理、72.000bpm、GOOD/91.271；NORMAL_FAST 112.000bpm、GOOD/89.167；POOR_CONTACT、NOISY、NO_SIGNAL均无效且无BPM；DROPOUTS仅780连续处理、INVALID/DATA_GAP/UNKNOWN。完整实值和重跑方法见 [信号处理验收](docs/signal-processing.md) |
| `scripts\capture.cmd` | 步骤05/06沿用实拍：已重生成 `00-login.png`（2360×1520）、`01-subject-devices.png`、更新后的 `02-connection-calibration.png`（均2880×1800物理像素/逻辑1440×900）、`03`–`06`、`07`–`09`（1800×1400）。已目检 `02`：顶部“步骤 05 · 模拟采集”、保存 v1、运行中合成波形、`RAW ADC · SIMULATED`、100Hz、360条累计、来源`SIMULATED / GENERATED`、冻结版本v1、暂停/停止可用；琥珀真实串口/校准待办提示完整可见。步骤06不改界面控件，没有把预览改称实时处理 |
| 真实启动隔离烟测 | 步骤05收尾已用隔离 `PULSELAB_DATA_DIR` 与 Qt offscreen 启动 Release `PulseLab.exe`，3秒后仍运行并创建 `db/pulselab.sqlite3` 与 WAL；结束进程后 `pulselab_db info` 报告 **schema version 4**、`journal mode wal`、`schema_migrations` 4行且业务表均为空，退出码0；临时根随后清理。步骤06仅新增纯算法库/工具与测试，不改启动流程或迁移 |

Qt offscreen 环境可能打印 `QFontDatabase: Cannot find font directory` 警告但测试照常通过；真实 Windows 捕获中文完整显示。目录/连接页面通过真实 Qt 控件交互自动测试与独立渲染截图验证，未进行真人长时间手工试用；`01`/`02` 及后续页面展示的是捕获脚本临时库内一次性合成演示记录，不是应用预置数据，也不是真实测量。`pulse_processing` 直接运行 12 passed 与 CTest **6/6** 是两条实测证据：前者列算法断言通过项，后者证明独立进程、依赖与退出行为。步骤06的算法测试为合成/去标识 ADC 的工程验证，不是临床准确度试验。详见 [信号处理参考算法与验收](docs/signal-processing.md)、[配置、模拟数据源与合成回放](docs/synthetic-acquisition.md)、[受测者与设备目录验收](docs/subject-device-directory.md)、[账号设置验收](docs/authentication.md) 与 [步骤03存储记录](docs/storage.md)。

## 步骤 07–11 无硬件集成结果（2026-12-28 验收缺陷修复后复跑）

- `scripts\capture.cmd`（`scripts\pulselab.ps1 capture`）退出码 0：临时库真实启动 `MainWindow` 并驱动界面，先保存并启用教学规则 v1（60–95 bpm、连续 1.0 s、冷却 5 s），再运行 `NORMAL_FAST` 合成流，让实际监测/告警/趋势/报告数据出现在最终截图里。`03-monitoring.png` 实拍到合成快速心率 112 bpm、GOOD/89%、原始/处理/结果计数增长、已触发高心率提示及双波形；`04-alerts.png` 实拍到 `v1 · 已启用`、112.0 bpm / 阈值95.0触发1条及确认处理按钮；`05-history.png` 实拍到从 SQLite 查询的49条结果、17条有效、112.0均值、趋势曲线与明细；`06-report.png` 实拍到 PDF/CSV 导出成功提示和最近两条真实文件。十张预览均由真实控件 `grab()` 生成，无网页截图或合成贴图。
- 捕获工具从临时 `build/windows/capture-report-proof` 实际得到 PDF（`%PDF-1.4`）和 UTF-8 BOM CSV（43 列）；导出件与审计只属于一次性演示，不纳入交付目录，重新运行捕获会重建并校验。历史明细、总览数字和导出件都来自同一临时 SQLite。
- `scripts\test.cmd` 最终 Release 复跑 **6/6通过**（`pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_acquisition`、`pulse_processing`、`pulse_storage`），47.61 秒；未新增测试文件或测试方法，仍用既有回归确认未引入回归。步骤07–11验收修复的补充证据来自 A 的原回放 JSON/探针与只读导出核对，而非新增自动测试；详见 [步骤07–11工作流与验收修复](docs/monitoring-workflow.md)。
- **验收修复摘要**：正常完成/主动停止/致命错误分别落为 `COMPLETED`/`INTERRUPTED`/`ABORTED` 且终态带结束时间；500 ms 无新样本清掉旧 BPM/质量并清零告警持续时间，恢复必须重新形成有效窗口；每个 `SourceGap` 持久化；CSV 输出 43 列且按记录类型值列对齐；RESULT 补齐设备号、采集/接收/处理时间、起止窗口追踪、快照与算法版本，固件/协议以“未提供（SIMULATED 模拟数据）”明确占位；未确认时确认时间留空、无效结果不给数值 BPM；PDF 不再输出虚构的 `#0` 快照块。

## 当前边界与明确未做

- **界面 1–6 均为真实 Qt 工作区**：目录、配置/合成源继续工作；界面 3 的“开始监测/暂停采集/结束监测”会按冻结快照消费合成原始样本、运行参考算法并落库结果与会话；界面 4 的规则保存、告警确认以及界面 5 的查询、界面 6 的导出都是真实服务调用（不依赖真实硬件）。
- **步骤06算法库已接入界面3**：`pulselab_processing` 对合成ADC流实时处理，无效状态不出BPM；`MonitoringService` 在预热不足时跳过输出，在质量不合格/缺段时不产生告警并保留结果追溯。独立 `ConnectionPage`（界面2）仍只驱动原始模拟/回放，不自动等于界面3的持久监测会话。
- 步骤 04 的“设备”仅指**本地模拟设备登记**；没有检测到货设备、没有真实串口、没有校准、没有在线心跳。设备显示的是登记/启用状态和来源，不是已连接的真实硬件。
- 步骤 05 的合成源/合成回放只用于开发与教学演示，不是实测数据；步骤 07–11 的实时监测只消费 `SIMULATED` 合成流，原始样本、处理结果、会话、告警与导出审计均写入本地 SQLite。界面 3 的暂停不产生新样本、继续有界补发；结束监测会收尾会话且未完成窗口不生成心率结果。步骤 07–11 已交付的是**无硬件完整软件闭环**；真实串口、真实校准、ESP32 联调仍未开始，不能用合成演示当作实测或诊断。
- 账号增补含注册、按角色登录、修改本人昵称/登录密码、可选本机手机号绑定和退出重登；没有默认管理员/默认密码、短信/邮箱验证码、手机号登录或找回密码、管理员用户管理页、角色级业务权限细分、云同步。手机号仅作本机可选资料，不做运营商/持有者验证。
- 不登记真实受测者身份，不采集身份证号、病历或人脸；教学业务只用教学假名，账号表与教学业务数据独立。手机号只存于账号表，写入教学数据的仍是教学假名。
- 受测者与设备“停用”保留数据库记录与历史，不提供物理删除；步骤 07 及之后的持久监测会话只允许选择仍启用的项目和对应来源，历史结果继续保留。界面 2 的快速合成/回放工作区仍是步骤 05 的内存预览，不与界面 3 的持久监测会话混作一条；合成数据始终不作为真实测量。

步骤 01–11 口径与实装文档：[模块与技术实现介绍](docs/modules-and-technologies.md)、[架构边界](docs/architecture.md)、[数据字典（SQLite v4）](docs/data-dictionary.md)、[本地账号注册、登录与账户设置](docs/authentication.md)、[受测者与模拟设备目录](docs/subject-device-directory.md)、[配置、模拟数据源与合成回放](docs/synthetic-acquisition.md)、[信号处理参考算法与验收](docs/signal-processing.md)、[步骤07–11工作流与验收修复](docs/monitoring-workflow.md)、[待硬件确认事项](docs/requests-to-hardware.md)、[需求追踪](docs/requirements-traceability.md)、[存储层验收记录](docs/storage.md)。
