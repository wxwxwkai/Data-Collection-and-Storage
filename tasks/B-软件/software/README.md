# 脉迹 PulseLab · C++/Qt 桌面软件

教学脉搏监测项目的原生桌面客户端。软件基线是 **C++17 + Qt 6 Widgets + CMake**，数据库是本地 SQLite；不使用 Web、HTML 视图、QWebEngine 或 Python 运行时。

> 当前按照《[软件任务卡](../任务卡.md)》`B-SW-v0.7` 完成了**步骤 01–04**：需求/架构/数据契约、原生六页骨架、SQLite 存储层、**受测者与模拟设备目录**。并按成员要求增补了**本机账号注册、管理员/用户登录、账户设置与退出登录**。`PulseLab.exe` 启动先打开登录页，验证成功后才进入工作台；左下角显示头像、昵称与角色入口，可打开设置改昵称、登录密码、绑定本机手机号或退出登录。当前**界面 1 已接真实 SQLite 目录**；界面 2–6 仍是明确标注的原生预览，步骤 05–13 的模拟采集、算法、告警、历史、导出和真实硬件尚未实现，不能把登录/存储/目录的证据当作它们已完成。

## 启动后先做什么

首次启动且本地没有管理员时，先点击登录卡底部的“注册管理员账号”，填写 ID、密码和确认密码创建首位管理员；之后底部入口为“注册用户账号”，可以注册普通用户。在登录卡输入 ID 与密码，**左下“管理员登录”**供管理员使用，**右下“用户登录”**供普通用户使用，二者不能混用。验证成功才进入工作台；任何登录失败统一显示“ID或密码错误”并清空密码。注册和登录均无需手机号。

- 账号 ID：3–32 位 ASCII 字母、数字、下划线、点或短横线，不区分大小写判重；ID 不是受测者的教学假名。屏幕显示昵称，不把登录 ID 当作可随意改动的姓名。
- 密码：8–128 位，两次输入相同。只存随机盐和 PBKDF2-HMAC-SHA256（210000 次迭代）派生值，不保存明文。没有默认密码、不发短信、不访问网络。
- **账户设置**：登录后的左下角头像昵称按钮打开原生弹窗。昵称页可改 1–24 个 Unicode 字符的显示昵称，保存后侧栏即时刷新；密码页验证当前密码，新密码 8–128 位且不得与旧密码相同，成功后旧密码失效并重新加盐派生；手机号页可填写或更换一个 11 位大陆手机号，唯一约束保证一号只能绑定一个本机账号，改绑即释放旧号。手机号仅为本机可选资料，不发送验证码，不用于登录或找回密码；未绑定时可留空。左侧底部“退出登录”关闭工作台和弹窗，返回干净的登录页。
- **受测者与模拟设备目录**：在界面 1 可新增教学假名、改名、停用/重新启用受测者；可登记、改名、停用/重新启用模拟设备。每一条设备记录醒目标注 `SIMULATED` 并带 `SIM-XXXXXX` 编号，不冒充真实硬件；真实硬件当前只有“未接入”边界，没有串口连接或伪造在线。所有有效操作从 SQLite 回读，重开程序仍在；停用只是保留记录并禁止后续选用，不删历史。
- 详细流程、职责、安全行为和实测证据见 **[本地账号注册、登录与账户设置](docs/authentication.md)** 与 **[受测者与模拟设备目录](docs/subject-device-directory.md)**。

![原生 Qt 登录界面](docs/previews/00-login.png)

## 当前界面

| 顺序 | 原生 Qt Widgets 界面 | 当前性质 | 预览 |
|---:|---|---|---|
| 00 | 本地账号登录 | 真实启动入口，账号校验与本地数据库 | [00-login.png](docs/previews/00-login.png) |
| 01 | 受测者与设备管理 | **步骤 04 真实目录**，新增/改名/停用/启用持久化 | [01-subject-devices.png](docs/previews/01-subject-devices.png) |
| 02 | 连接与校准 | 原生界面预览，步骤 05 实现模拟源/配置，真实串口留到最后 | [02-connection-calibration.png](docs/previews/02-connection-calibration.png) |
| 03 | 实时脉搏监测 | 原生界面预览，步骤 07 接算法与实时数据 | [03-monitoring.png](docs/previews/03-monitoring.png) |
| 04 | 异常告警 | 原生界面预览，步骤 08 接规则/确认/建议 | [04-alerts.png](docs/previews/04-alerts.png) |
| 05 | 历史趋势分析 | 原生界面预览，步骤 09 接查询与聚合 | [05-history.png](docs/previews/05-history.png) |
| 06 | 报告导出 | 原生界面预览，步骤 10 接原生 PDF/CSV | [06-report.png](docs/previews/06-report.png) |
| 07 | 账户设置：昵称 | 真实原生弹窗 | [07-account-settings.png](docs/previews/07-account-settings.png) |
| 08 | 账户设置：登录密码 | 真实原生弹窗 | [08-account-password.png](docs/previews/08-account-password.png) |
| 09 | 账户设置：手机号 | 真实原生弹窗 | [09-account-phone.png](docs/previews/09-account-phone.png) |

所有预览由真实 Qt `LoginWindow`、`AccountSettingsDialog`、`MainWindow` 及页面控件渲染，不是网页截图或设计稿。登录成功前工作台与预览内容不可见。`docs/previews` 是截图目录名，不表示界面 01 仍是假页面：它现在由 `SubjectDevicePage` 读取实际数据库。捕获脚本会自动在临时 SQLite 中创建一次性演示账号、3 个演示假名和 2 台模拟设备（其中各有一个停用状态），图中的 `preview_user`、`小艾同学`、`138****8000`、`教学受试者甲/乙/丙`、`模拟脉搏采集器 A/B` 与 `SIM-…` 都不是默认账号、默认隐私资料或真实硬件。界面 2–6 的静态装饰/空状态明确写着待连接、等待测量、未配置等，不伪造测量。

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

REM 构建并运行全部四套 Qt Test，使用 Qt offscreen
scripts\test.cmd

REM 重新捕获登录页、工作台、账户设置三页及六个主窗口页面为 PNG
scripts\capture.cmd
```

`build.cmd -Clean` 向 CMake 传 `--clean-first`。要彻底重建时先关闭 PulseLab，再删除被忽略的 `build\windows` 并运行 `scripts\configure.cmd`。预设 `windows`、`windows-release`、`windows-debug` 使用 `CMAKE_BUILD_PARALLEL_LEVEL=1` 避开本机 MSVC 18 单目标预设的静默失败；`test.cmd` 当前实际构建 `tst_ui_smoke`、`tst_auth`、`tst_directory`、`tst_storage` 四个目标后运行 CTest。

默认 Release 输出在 `build/windows/bin/Release`：

- `PulseLab.exe`：桌面应用，启动先显示登录页；需要 Qt 运行库，开发时用 `scripts\run.cmd`。
- `tst_ui_smoke.exe`、`tst_auth.exe`、`tst_directory.exe`、`tst_storage.exe`：四套测试可执行文件。
- `pulselab_db.exe`：步骤 03 本地存储管理命令。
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

当前是 SQLite **模式 v4**：15 张 `STRICT` 表（含模式版本表与 `app_users`）、17 个显式索引、4 个内嵌迁移，资源文件为 `db/0001_initial_schema.sql`、`db/0002_local_accounts.sql`、`db/0003_account_profile.sql` 与 `db/0004_subject_directory_update.sql`。v1/v2/v3 旧库启动时只追加缺失迁移，不重写已交付迁移，不删业务数据。v4 不新增表或索引，仅重建 `subjects` 更新守卫：允许修正教学假名、切换启用状态及更新时间，继续锁定主键/创建时间并禁止删除受测者；`devices` 的更新守卫继续只允许显示名、启用状态及更新时间，设备号、来源和创建时间不可改。详细字段见 **[SQLite 数据字典](docs/data-dictionary.md)**，迁移/约束/事务/备份历史验收见 **[存储层实现与验收记录](docs/storage.md)**（该记录保留步骤 03 当时 v1 的历史测试事实，后增 v2–v4 以本文、数据字典、认证文档和目录文档为准）。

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
| `pulselab_ui` | `src/ui/` | 原生 `LoginWindow`、`AccountSettingsDialog`、`MainWindow`、`ApplicationController`、带账号入口的 `Sidebar`；步骤04真实 `SubjectDevicePage` 及界面2–6的原生预览控件 |
| `pulselab_services` | `src/services/` | `AuthService`（首位管理员、普通用户注册、角色认证、本人资料更新）、PBKDF2 密码散列；步骤04 `SubjectDeviceService` 输入校验、目录读写与错误转换 |
| `pulselab_storage` | `src/storage/`、`db/`、`src/tools/` | SQLite 迁移/校验、参数化 `StorageRepository`、`AccountRepository`（账号与本人资料）、事务、备份校验与新空根恢复、`pulselab_db` |
| `pulselab_domain` | `src/domain/` | 命名空间/模块类型边界 |
| `pulselab_datasource` | `src/datasource/` | 数据源边界占位；未打开串口，未写 ESP32 协议 |
| `pulselab_processing` | `src/processing/` | 信号处理边界占位；未实现滤波或心率算法 |
| `tst_ui_smoke` | `tests/tst_ui_smoke.*` | 原有六页窗口冒烟、原生无 Web、无伪造数据 |
| `tst_auth` | `tests/tst_auth.*` | 账号增补测试：PBKDF2、v1升级、v2→v3回填、注册、加盐/非明文、认证角色、登录界面与控制器；本人昵称/密码/手机号校验与持久化、设置三页、侧栏刷新、退出重登 |
| `tst_directory` | `tests/tst_directory.cpp` | 步骤04两段集成测试：真实 SQLite 服务校验/新增/改名/停用启用/重开；真实 `SubjectDevicePage` 点击输入、错误提示、编辑取消、持久化、模拟来源标记、长文本/计数/滚动与重开 |
| `tst_storage` | `tests/tst_storage.*` | 存储测试：迁移/幂等/摘要、路径/pragma/索引计划、仓储往返、拒绝非法事实、批次回滚、告警确认追加、备份恢复隔离、篡改/目标拒绝；适配模式 v4 及目录更新语义 |
| `pulse_preview_capture` | `tests/preview_capture.cpp` | 独立开发工具，在临时根用真实登录/目录服务准备演示数据、捕获真实登录页、设置三页与主窗口六页；不链接进应用 |

中文源码路径下本机 AUTOMOC 对包含 `Q_OBJECT` 的 UI/认证测试目标失败，因此 `pulselab_ui`、`tst_ui_smoke`、`tst_auth` 关闭 AUTOMOC 并维护手工生成 MOC；修改这些目标带 `Q_OBJECT` 的头文件后必须重新生成相应 MOC。`tst_storage`、`tst_directory` 不使用目标级 AUTOMOC，保持普通 C++/Qt 编译。这仍是纯 C++/Qt 原生构建，不引入外部代码生成运行时或脚本依赖。

## 最终验证记录（2026-12-25，Release，步骤 04 收尾时实测）

| 验证 | 实际结果 |
|---|---|
| `scripts\build.cmd` | 最终 Release 全目标成功，`pulselab_ui`、`pulselab_services`、`PulseLab.exe`、`pulselab_db`、四套测试及捕获工具均更新/链接 |
| `scripts\test.cmd` | 最终复跑 CTest **4/4 Passed**：`pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_storage`，零失败；四套均在 Qt offscreen 下真实执行 |
| `tst_directory` | 两段业务/界面集成通过：服务校验空值/控制字符/Unicode 长度边界32与64/重复大小写不敏感、只读字段与非法状态约束、模拟设备 `SIM-XXXXXX` 与 `SIMULATED`、改名不改号、停用启用、更新时间单调、拒绝后不破行、同库重开与干净新库；真实页面完成新增、重复拒绝、编辑/取消/保存、停用/启用、计数与输入清空、超长与空输入提示、长名称省略/tooltip、列表滚动、重开后状态/停用保留、无真实硬件声明 |
| `tst_auth` | Qt Test **12 passed, 0 failed, 0 skipped**（含 init/cleanup）；认证、设置与退出用例随模式 v4 全部通过，未因目录迁移回归；后端 `tst_storage` 亦全通过并核对 v4 的15表/17索引/4迁移与含 `app_users`、模拟设备的备份恢复 |
| `scripts\capture.cmd` | 重生成 `00-login.png`（2360×1520）、`01-subject-devices.png`（2880×1800 物理像素，逻辑1440×900）、`02`–`06`、`07`–`09`（1800×1400）。已目视核对 `01`：左侧头像昵称仍在，顶部3个受测者/2台设备/正常SQLite，整行 `SIMULATED · SIM-XXXXXX`，停用/启用状态明确；账户设置三页 ID、昵称、脱敏手机号完整显示，无文字裁切 |
| 真实启动隔离烟测 | 用隔离 `PULSELAB_DATA_DIR` 启动最终 Release `PulseLab.exe`，保持运行并创建 `db/pulselab.sqlite3` 与 WAL；退出后 `pulselab_db info` 报告 **schema version 4**、`journal mode wal`、`schema_migrations` 4 行，退出码0；临时测试根随后清理，未写入真实受测者或凭据 |

Qt offscreen 环境可能打印 `QFontDatabase: Cannot find font directory` 警告但测试照常通过；真实 Windows 捕获中文完整显示。目录页面通过真实 Qt 控件交互自动测试与独立渲染截图验证，未进行真人长时间手工试用；`01` 展示的是捕获脚本临时库内一次性合成演示记录，不是应用预置数据。命令、实际数值、界面与测试输出以本机运行结果为准；成员提交前仍应按课程要求亲自复现并理解 AI 协助的代码。详见 [受测者与设备目录验收](docs/subject-device-directory.md)、[账号设置验收](docs/authentication.md) 与 [步骤 03 存储记录](docs/storage.md)。

## 当前边界与明确未做

- **界面 1 是实装**：`SubjectDevicePage` 经 `SubjectDeviceService` 读写 SQLite，新增/改名/停用/启用及模拟设备登记持久化。**界面 2–6 仍是原生界面预览**，尚未把波形/监测/告警/历史/报告按钮接到业务服务。
- 步骤 04 的“设备”仅指**本地模拟设备登记**；没有检测到货设备、没有真实串口、没有校准、没有在线心跳。设备显示的是登记/启用状态和来源，不是已连接的真实硬件。
- 尚未实现步骤 05–13 的模拟数据源、回放、采样配置快照、滤波/心率/质量算法、告警规则引擎、历史聚合、Qt 原生 PDF/CSV 导出、无硬件全链路综合验收或真实连接联调；`calibration_records` 与 `export_records` 仍只是存储外壳。
- 账号增补含注册、按角色登录、修改本人昵称/登录密码、可选本机手机号绑定和退出重登；没有默认管理员/默认密码、短信/邮箱验证码、手机号登录或找回密码、管理员用户管理页、角色级业务权限细分、云同步。手机号仅作本机可选资料，不做运营商/持有者验证。
- 不登记真实受测者身份，不采集身份证号、病历或人脸；教学业务只用教学假名，账号表与教学业务数据独立。手机号只存于账号表，写入教学数据的仍是教学假名。
- 受测者与设备“停用”保留数据库记录与历史，不提供物理删除；停用后不能被将来新会话选作新建会话来源，该“禁止新会话”约束将在步骤 05/07 接入会话时一并验证。

步骤 01 口径与实装文档：[架构边界](docs/architecture.md)、[数据字典（SQLite v4）](docs/data-dictionary.md)、[本地账号注册、登录与账户设置](docs/authentication.md)、[受测者与模拟设备目录](docs/subject-device-directory.md)、[待硬件确认事项](docs/requests-to-hardware.md)、[需求追踪](docs/requirements-traceability.md)、[存储层验收记录](docs/storage.md)。
