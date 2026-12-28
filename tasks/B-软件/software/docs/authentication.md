# 本地账号注册、登录与账户设置（成员增补功能）

| 项目 | 内容 |
|---|---|
| 日期 | 2026-12-25 |
| 需求来源 | 成员先要求一个注册和登录界面（登录或注册时不绑定手机）：启动先显示登录，主区为 ID 和密码，下方左“管理员登录”、右“用户登录”，成功进入原 C++/Qt 脉迹工作台，失败提示“ID或密码错误”。成员随后要求在登录后的工作台左下角增加头像、昵称按钮，点击打开设置，可改昵称、改密码、绑定手机号和退出登录 |
| 实现边界 | 纯 C++17 + Qt 6 Widgets / Qt Core / Qt Sql；仅本机 SQLite；不访问网络、不引入 Web、短信、邮箱、第三方登录或新的运行时依赖 |
| 性质 | 在步骤 02/03 的原生骨架与存储库之上增补的入口与账户功能；步骤 06 完成后认证与设置全部保留回归，不表示实时持久化、报告或真实硬件已完成 |
| 后续状态 | 步骤 04 已将界面 1 从预览替换为真实目录并追加 `0004_subject_directory_update.sql`；步骤 05 将界面 2 接上真实配置快照/合成采集路径并复用 `config_snapshots`，步骤 06 交付独立信号处理参考库且不新增迁移或接入界面 3。当前为模式 **v4**、15 张表、17 个显式索引、4 个内嵌迁移，最终 CTest **6/6**；账户专项仍为 12 个通过项。本文测试耗时与第一次模式 3 烟测是成员增补时点的历史数字，当前验收见[信号处理验收](signal-processing.md)、[模拟采集说明](synthetic-acquisition.md)与 [README](../README.md) |

![原生 Qt 登录界面](previews/00-login.png)

## 1. 用户流程

1. **首次启动**：`PulseLab.exe` 打开本地业务库并应用模式迁移；主窗口先显示原生 `LoginWindow`，登录页没有任何伪造的受测者、测量值或账号。
2. **创建首位管理员**：首次没有管理员账号时，登录卡底部显示“注册管理员账号”；点击进入“创建管理员账号”对话框，输入 ID、密码、确认密码后创建。该首启入口在已有管理员后不再用于创建管理员。不设默认密码。
3. **注册普通用户**：创建首位管理员后，底部入口变为“注册用户账号”。填入符合规则的 ID 与两次相同密码，提交创建普通用户。普通用户注册不能创建管理员；未创建管理员时提示先创建管理员。登录和注册均无需手机号。
4. **登录**：在登录卡主区输入 **ID** 和 **密码**，按账号角色点击相应入口：下排**左侧“管理员登录”**、**右侧“用户登录”**。同一用户名和密码只在其实际角色对应的入口成功；选错角色、停用、账号不存在或密码错误均失败。
5. **进入工作台**：验证成功后，密码框清空，登录窗口隐藏，创建并显示项目原有的 `MainWindow`。左上品牌/六页导航保持原样，新增身份入口只放在左下侧栏原说明卡上方：圆形头像字（取昵称首字符）、昵称和角色按钮；长昵称以省略号显示，Tooltip 给出完整值。两个角色进入同一个教学观察工作台。
6. **打开账户设置**：点击左下头像/昵称按钮打开原生 `AccountSettingsDialog`。顶部三个页签为“昵称”“登录密码”“手机号”；左侧资料栏显示头像、昵称、角色、完整或省略的登录 ID 和脱敏手机号。保存后侧栏昵称、头像和设置侧栏即时刷新；登录 ID 与角色只读。
7. **退出登录**：设置左侧底部“退出登录”会关闭并销毁当前工作台和设置弹窗，清除登录表单并回到登录窗口。之后须重新输入 ID 和密码；没有离线自动重入或保留上次用户会话。
8. **失败反馈**：登录失败统一显示 **“ID或密码错误”**，不区分是 ID 不存在、密码错误、角色入口不匹配还是账号停用；同时清空密码框并保留登录窗口。注册和各设置表单在字段附近分别提示可操作错误；存储故障不会被伪装成成功。

> 登录、注册和账户资料流程均不使用手机号、邮箱或第三方身份，也没有默认管理员口令、找回密码或短信验证码。手机号是登录后在设置中主动填写的**本机账号资料**：只保存在本机 SQLite，可更新，不能代替 ID/密码登录或找回密码。ID 不是受测者教学假名：账号资料与受测者、设备、采集事实分开，教学监测记录仍使用教学假名，不把真实手机号写入教学业务数据。

## 2. 代码结构与职责

| 文件 | 职责 |
|---|---|
| [`src/services/password_hasher.h`](../src/services/password_hasher.h)、[`.cpp`](../src/services/password_hasher.cpp) | 纯 Qt Core 的 PBKDF2-HMAC-SHA-256、随机盐、恒定时间比较。 |
| [`src/storage/account_repository.h`](../src/storage/account_repository.h)、[`.cpp`](../src/storage/account_repository.cpp) | 参数化查询本地账号、插入、计数；查询/更新昵称、密码派生值、手机号绑定，记录成功登录时间；不缓存明文密码。 |
| [`src/services/auth_service.h`](../src/services/auth_service.h)、[`.cpp`](../src/services/auth_service.cpp) | 首位管理员初始化、普通用户注册、按角色认证；`accountProfile`、`changeNickname`、`changePassword`、`bindPhoneNumber`；事务内二次检查并发重复和手机号唯一性。 |
| [`db/0002_local_accounts.sql`](../db/0002_local_accounts.sql)、[`db/0003_account_profile.sql`](../db/0003_account_profile.sql) | v2 新建账号表；v3 以追加迁移增加昵称、可选手机号与非空唯一部分索引，并把已有账号昵称回填为原登录 ID。不改已交付迁移。 |
| [`src/ui/login_window.h`](../src/ui/login_window.h)、[`.cpp`](../src/ui/login_window.cpp) | 原生登录窗口及管理员创建/用户注册对话框，按钮位置、密码掩码、统一错误文案。 |
| [`src/ui/account_settings_dialog.h`](../src/ui/account_settings_dialog.h)、[`.cpp`](../src/ui/account_settings_dialog.cpp) | 原生账户设置弹窗：头像资料侧栏、三页签表单、表单校验与反馈；发出 `profileChanged` 和 `logoutRequested`，不直接管理主窗口生命周期。 |
| [`src/ui/widgets/sidebar.h`](../src/ui/widgets/sidebar.h)、[`.cpp`](../src/ui/widgets/sidebar.cpp) | 左下头像昵称按钮 `accountBadgeButton`、`setAccountIdentity` 更新和 `accountButtonClicked` 信号；不侵入六页教学界面。 |
| [`src/ui/application_controller.h`](../src/ui/application_controller.h)、[`.cpp`](../src/ui/application_controller.cpp) | 未登录只显示 `LoginWindow`；成功后创建原 `MainWindow`、把当前账号资料交给侧栏并连接设置；`showAccountSettings`、`logout`、会话期设置对象生命周期。 |
| [`src/main.cpp`](../src/main.cpp) | 打开 `StorageLocations::fromEnvironment()` 指定的本地数据库，创建 `AuthService` 与 `ApplicationController`，显示登录页。数据库打不开则报错退出。 |
| [`tests/tst_auth.h`](../tests/tst_auth.h)、[`.cpp`](../tests/tst_auth.cpp) | 10 个业务测试方法（含初始化/清理 Qt Test 报告 12 项）覆盖密码派生、迁移升级与昵称回填、注册规则、加盐/非明文、认证角色/停用、登录界面、两角色进入工作台；以及资料更新校验、持久化/改密重新加盐/手机号唯一与释放、设置三页和退出重登。 |

Qt Core 自带 `QMessageAuthenticationCode` 与 `QCryptographicHash`，因此没有新增密码学库、网络库或 Python 依赖。

## 3. 本地账号存储

`app_users` 是一张独立的 `STRICT` 表，字段定义见迁移文件与[数据字典](data-dictionary.md)第 8 节“app_users（模式 v3 起：本机应用账号与可选资料）”。`0002` 创建基础字段，`0003` 增补 `nickname`、`phone_number` 及手机号唯一部分索引；步骤 04 的 `0004` 只重建 `subjects` 更新守卫，不改变账号表。

- `login_id`：去首尾空格的 3–32 位 ASCII 字母、数字、下划线、点或短横线，`UNIQUE COLLATE NOCASE`，同一 ID 仅大小写不同视为重复。
- `role`：仅 `USER` 或 `ADMIN`，由服务固定写入；普通注册不能提权，账户设置不提供角色修改。
- `nickname`：非空、去首尾空白后 1–24 个 Unicode 字符；不允许控制、格式、代理、行/段分隔符等字符，合法昵称允许中文、字母、数字和常用符号；显示前再次取首字符作头像字。新注册账号和新库默认资料由服务使用 `login_id` 作初始昵称；v3 升级将已有账号昵称也回填为原 `login_id`（SQL 取前 24 字符），不改其凭证或角色。
- `phone_number`：可空的本地 11 位大陆手机号格式值（整串 trim 后必须匹配 `1[3-9]` 后九位 ASCII 数字，不接受内部空格/短横线）；非空时由唯一部分索引 `ux_app_users_phone_number` 保证一机一号，空白记为 SQL `NULL`。改绑直接替换当前账号值并更新 `updated_at_utc_ms`，旧号不保留历史、不成为其他身份标识。没有单独的短信验证时间或验证码栏；未验证运营商归属或真实持有，不用于登录、找回密码或业务记录。
- `password_salt`：16 字节随机盐，`BLOB`；`password_hash`：32 字节派生结果，`BLOB`。数据库 CHECK 强制类型与长度，`kdf_algorithm` 必须为 `PBKDF2-HMAC-SHA256`，迭代次数在合理范围内。
- `is_active`、`created_at_utc_ms`、`updated_at_utc_ms`、`last_login_at_utc_ms`：账号状态与审计时间。成功登录只更新最近成功登录时间；失败和停用账号不更新。资料修改在事务中更新 `updated_at_utc_ms`，不修改登录 ID、角色、创建时间或最近登录时间。

新库自动依次应用 `0001_initial_schema.sql`、`0002_local_accounts.sql`、`0003_account_profile.sql` 与步骤 04 的 `0004_subject_directory_update.sql`，当前模式版本为 **4**，共 15 张表、17 个显式索引、4 个内嵌迁移。旧 v1 或 v2 数据库启动时只追加缺失迁移，不删业务数据：`tst_auth` 既以原始 v1 DDL/校验历史构造旧库并验证升级保留教学假名和迁移校验值，也在 `migrationAddsLocalAccountsTable` 追加保留场景，验证 v1 库追加账号和目录更新后旧教学记录保留；另在 `profileMigrationBackfillsNicknameFromLoginId` 构造真实 v2 校验历史及已有加盐账号，确认升级后凭证仍可登录、昵称回填为登录 ID、手机号为空。`app_users` 及新增列列入一致性备份的表行数校验；现有 `tst_storage` 以 v4/15表/17索引/4迁移、`tst_auth` 以账户数据保留重跑通过。

## 4. 密码、资料与退出行为

- 注册密码长度 **8–128 位**；两次输入必须一致。允许空格、中文等多字符密码，但界面不记录或回显密码。修改密码还要求输入**当前密码**，新密码长度 8–128、两次一致、且不得与当前密码相同。
- 盐由 `QRandomGenerator::system()` 生成；每位账号无论密码是否相同都使用独立盐，因此存储散列不同。存储只含盐和派生结果，不保存明文密码或可逆加密。改密验证当前密码后生成全新随机盐，重新派生并同时更新凭证与 `updated_at_utc_ms`；旧密码随即失效，新密码生效，原角色/昵称/手机号保留。
- 默认 **PBKDF2-HMAC-SHA-256，210000 次迭代**，输出 32 字节；派生实现用 RFC 8018 的公开测试向量校验，并用恒定时间比较来判断散列是否相等。
- 登录按入口角色认证。未知 ID 也执行一次同等默认成本的派生，避免用明显的响应时间差枚举是否存在；全部认证失败对外使用同一提示。
- 注册以 `BEGIN IMMEDIATE` 事务写入，写入前在事务内再次检查管理员唯一性和重复 ID；失败回滚。唯一约束/索引兜底，防止并发或直接写库制造多个管理员／重复账号。账户设置全部以当前账号 `id` 为条件并二次检查 `is_active`，不接受表单提供登录 ID/角色/其他账号 ID。
- 昵称、密码或手机号校验失败时字段和数据库不变，并保留可编辑表单；成功反馈在表单内显示，手机号状态与侧栏脱敏号码同步刷新。改密或改昵称不会自动退出；点击“退出登录”明确结束当前会话，主窗口隐藏并由控制器延迟销毁，设置弹窗同时关闭，返回干净登录页。
- 账号状态停用后无法登录（目前没有专门的管理页面来停用账号，该行为由服务/存储测试覆盖）。没有默认账号、默认密码或验证码后门。

## 5. 界面与操作证据

![登录后的工作台，左下为账号入口](previews/01-subject-devices.png)

![账户设置：昵称](previews/07-account-settings.png)

![账户设置：修改登录密码](previews/08-account-password.png)

![账户设置：绑定本机手机号](previews/09-account-phone.png)

以上图片由 `pulse_preview_capture.exe` 在临时 SQLite 库中注册真实测试账号、调用真实普通用户登录并打开真实 `AccountSettingsDialog` 三页后，用 Qt 控件 `grab()` 渲染 PNG；图中 `preview_user`、`小艾同学`、`138****8000` 均为一次性演示资料，不是默认账号或默认数据。预览文件是原生 Qt Widgets 渲染，不是网页截图或设计稿。

## 6. 实测与验收记录

2026-12-25 Release 构建，Qt 6.8.3 / MSVC 19.52 / SQLite 3.49.1，测试使用 Qt offscreen：

| 验证 | 实际结果 |
|---|---|
| `scripts\capture.cmd` | 成功构建并生成 10 张真实控件 PNG：登录 `00-login.png`、六个原工作台页面 `01`–`06`、新设置三页 `07-account-settings.png`、`08-account-password.png`、`09-account-phone.png`；已目视核对左下账号按钮与设置三页无文字裁切。步骤 04 后 `01` 已改为真实目录演示数据，其余原页面及设置截图重新生成。 |
| `scripts\test.cmd` | 步骤 06 最终复跑构建并运行 `pulse_ui_smoke`、`pulse_auth`、`pulse_directory`、`pulse_acquisition`、`pulse_processing`、`pulse_storage` 六套，CTest **6/6 Passed**：约 2.35 s、26.43 s、0.92 s、13.27 s、0.23 s、0.60 s，总计 44.03 s；账户专项的直接运行 12 passed 回归见 [README](../README.md)。成员增补时点为 **3/3**，步骤 04 为 **4/4**，步骤 05 为 **5/5**，历史耗时不再代表当前套数。 |
| `tst_auth` 全部自动项 | Qt Test **12 passed, 0 failed, 0 skipped**（含 init/cleanup，10 个业务测试方法）。新增通过项：v2→v3迁移回填旧昵称；昵称/手机号/密码校验、旧密码校验、改密换盐与旧密失效、手机号脱敏/唯一/释放/重绑、错误不落库与成功持久化；三页界面、默认/空昵称回退、消息反馈、侧栏头像昵称刷新、设置弹窗显示完整登录 ID、退出实际返回登录且清空并关闭工作台、退出后旧新密码重新登录角色正确。 |
| `tst_storage` | 模式期望同步为 v4（15 张表、17 个显式索引、4 个内嵌迁移，目录更新不增表/索引）；原有迁移/约束/事务/备份恢复测试及 `tst_auth` 的账户专项 12 项仍全部通过。 |
| `scripts\build.cmd` | Release 全目标成功，最终 `PulseLab.exe` 已重新链接账户设置与侧栏入口。 |
| 真实可执行启动烟测 | 完成步骤 04 后以独立临时 `PULSELAB_DATA_DIR` 启动最终 `Release\PulseLab.exe`，进程运行 3 秒后仍保持运行且真实创建 `db\pulselab.sqlite3` 及 WAL；随后 `pulselab_db.exe --data-root … info` 读到模式版本 **4**、`journal mode: wal`、`schema_migrations` 4 行、目录及业务表为空（无预置账号或演示教学数据），退出码 0；临时烟测根目录随后清理。成员增补当时首次烟测读到模式 3 是历史记录。 |

自动化操作使用真实 Qt 控件和信号；账户设置端到端测试通过真实按钮、输入框和退出按钮驱动，并非只测服务。没有做手动真人长时间使用、外部短信验证或生产安全审计。密码学实现面向本地教学入口，未做生产级安全认证、多设备同步、口令找回或抗物理内存取证承诺；成员提交前仍应按课程要求本人核对代码与结果并能说明。

## 7. 尚未包含

- 管理员用户管理、注销账号、短信/邮箱验证码、通过手机号找回或重置密码、手机号跨设备同步、角色级业务权限细分均不在本次要求内，未实现；手机号只作本机可选资料绑定，不是已验证的登录方式。
- 六个教学业务页面中，界面 1 已接真实目录、界面 2 已接真实无硬件配置/合成采集、界面 3–6 自步骤 07–11 起已接实时持久链路、告警确认、历史与原生报告（2026-12-28 验收修复后回归见[步骤07–11工作流](monitoring-workflow.md)）；本账户设置的实现与验证边界不变，仍不修改任何教学业务数据、原始采样或报告内容。真实硬件属于步骤 12。
- 不保存明文密码、不预留默认账号；这是本机账号，不提供远程服务或云同步。
