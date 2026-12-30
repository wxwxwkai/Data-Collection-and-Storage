# 普通用户个人档案、BMI 与账号管理（模式 v6）

## 1. 本轮口径

普通用户注册成功后，系统在同一事务中为其建立一份个人受测者档案，两者由 `app_users.subject_id` 一一关联。普通用户登录后，原来的“受测者与设备管理”页面切换为个人视图：左侧只显示自己的个人信息与 BMI，右侧仍保留采集设备管理；不再展示其他受测者的列表，也没有“新增受测者”。

管理员仍看到完整的“受测者档案 + 采集设备”管理页。普通用户注册后，其关联档案自动出现在管理员列表中，行内显示用户昵称、登录 ID、档案编号和“删除账号”入口。管理员删除的是普通用户的登录账号；对应档案停用后保留，历史数据不因删除账号而丢失。

## 2. 个人资料与 BMI

- 可填写年龄（0–130，0 表示未填写）、性别（未填写/男/女/其他）、身高（cm）、体重（kg）和 240 字以内的备注。
- 身高和体重须同时为空或同时有效；有效范围分别是 80–250 cm、20–300 kg。服务层先校验，数据库 `CHECK` 兜底，保存使用同一备注行的 UPSERT。
- BMI 仅用于成人教学参考：`BMI = 体重(kg) ÷ 身高(m)²`。中国成人筛查口径为 `<18.5` 偏瘦、`18.5–23.9` 正常、`24.0–27.9` 超重、`≥28.0` 肥胖。界面显示一位小数和“仅供参考，不作医学诊断”的说明，不把健康建议或临床结论写入采集数据。
- 两项都未填写时显示“— / 待计算”；只填一项显示“— / 待完善”；数值超出允许范围时显示“— / 范围有误”。已保存资料在重开页面后从 SQLite 回读。
- 该页顶部统计卡显示个人 BMI，已登记设备数及本地存储状态；采集设备卡片继续通过 `SubjectDeviceService` 操作真实数据库，设备编号和来源不会因个人档案视图改变。

## 3. 账号关联与删除规则

- `AuthService::registerUser` 在同一写事务内写入账号、创建 `account_owned=1` 的受测者档案并回填 `subject_id`。默认别名为 `用户%06d`（账号 ID），如被占用则用 `-1`、`-2`…后缀避让；任一语句失败整体回滚。
- `AuthService::userAccounts()` 只返回启用中的普通账号，管理员自己不在列表里。管理员页用返回的 `subjectId` 关联目录行；没有任何账号可关联的 `account_owned` 档案显示“账号已删除 / 已停用保留”。
- `AuthService::deleteUserAccount(actingAdminId,targetAccountId)` 在事务内验证操作者必须是启用管理员、目标必须是普通用户；先停用目标档案并更新时间，再删除目标 `app_users` 行。管理员账号不可被该接口删除，普通用户不能调用它删除其他账号。
- 删除普通账号后，该登录 ID 不能再登录，管理列表不再显示删除按钮；个人档案仍可按 `subject_id` 读取，保留身高、体重、备注及历史关联。删除账号不会修改该普通账号已产生的采集事实。
- 登录页只保留一个“用户登录”按钮；`LoginWindow` 按输入凭据自动核验管理员或普通用户身份，成功信号的 role 来自账号真实角色。`AuthService::authenticate` 仍严格校验请求角色，未放宽单元测试中的角色隔离。

## 4. 数据库模式 v6 与升级

迁移文件为 `db/0006_account_subject_health.sql`，追加到`0001`–`0005`之后：

| 对象 | 变化 |
|---|---|
| `app_users.subject_id` | 可空 `INTEGER`，外键指向 `subjects(id)`，`ON DELETE SET NULL`，`CHECK > 0` |
| `idx_app_users_subject_id` | `app_users(subject_id)` 的唯一部分索引（非空值），保证一个账号最多关联一份档案 |
| `subjects.account_owned` | `INTEGER NOT NULL DEFAULT 0`，`CHECK IN (0,1)`；1 表示由普通账号自动建立或接管 |
| `subject_notes.height_cm` | 可空 `REAL`，`CHECK` 80.0–250.0 |
| `subject_notes.weight_kg` | 可空 `REAL`，`CHECK` 20.0–300.0 |

升级旧库时，迁移为每个尚无 `subject_id` 的普通账号回填一个启用中的个人档案并建立唯一关联；管理员账号不建档。当前模式共 **18 张 STRICT 表、19 个显式索引、6 个内嵌迁移**（v5 带来 `board_measurements`、`board_events`、`subject_notes` 三张板卡联调相关表；v6 只扩展现有表和一个索引，不再增表）。

打开旧库时，v4→v5 仍按原规则写 `backups/before-board-v5-<时间戳>.sqlite3`；v5→v6 会先写 `backups/before-account-health-v6-<时间戳>.sqlite3`，再用 `VACUUM INTO` 备份，然后执行迁移。迁移完成仍校验嵌入目录、规范化 SQL 的 SHA-256、完整性与外键。自动化测试还通过真实旧版数据库验证升级保留账号/业务数据，并核对备份文件存在。

## 5. 实测证据

2026-12-30，Windows 11 x64、MSVC、Qt 6.8.3，Release 构建所有目标成功（含 `PulseLab.exe`、`pulselab_db.exe`、测试及捕获工具），随后运行 `scripts\pulselab.ps1 test`：CTest **7/7 通过、0 失败**，Qt Test 合计 **61 passed、0 failed、0 skipped**：

| CTest 套件 | 通过项 | 本轮覆盖 |
|---|---:|---|
| `pulse_controls` | 3 | 既有控件回归 |
| `pulse_ui_smoke` | 8 | 既有主窗口与页面回归 |
| `pulse_auth` | 14 | 新增普通用户自动建档、用户列表、权限保护、删除账号、个人信息/档案保留、单入口管理员登录及主窗口双角色模式与确认删除界面流程 |
| `pulse_directory` | 5 | 新增 BMI 分档/无效输入、身高体重范围校验、档案保存/重开/清空 |
| `pulse_acquisition` | 9 | 既有配置快照、模拟源、回放及页面回归，迁移到模式 v6 |
| `pulse_processing` | 13 | 既有参考算法回归 |
| `pulse_storage` | 10 | 既有迁移/不可变/回滚/备份恢复回归，更新为模式 v6、18 表、19 显式索引、6 迁移，并验证真实 v5→v6 升级备份和历史账号回填 |

`scripts\pulselab.ps1 capture` 退出码 0，重新生成 11 张真实 Qt 控件预览。`01-subject-devices.png` 为普通用户个人档案：预置 168.0 cm / 60.0 kg，界面显示 **21.3、正常**，右侧采集设备仍可用；`10-admin-subject-devices.png` 为管理员视图：演示普通用户“小艾同学”显示为“普通用户 · preview_user · 档案 #1”，带“删除账号”按钮，其他教学受试者和设备照常显示。捕获仅使用一次性临时数据库，不写入正式数据目录，也不访问真实串口或用户账号。截图是离屏控件渲染，顶部 ESP32 状态不表示本轮硬件测试结论。
