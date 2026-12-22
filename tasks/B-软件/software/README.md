# 脉搏数据采集与监测系统 · B 软件工作区

本目录是 B（软件）按当前指示放在 `tasks/B-软件/software/` 的**步骤 1–2 阶段成果**：G0 软件基线/接口问题清单，以及可独立启动、可自动验证的 **Qt 6 + Qt Widgets 原生桌面骨架**。它与任务卡约定的最终交付根目录 `software/` 目录结构一一对应，G1 前是否迁移由成员确认；当前不在未确认时移动任务卡或 A 的资料。

> 当前只是**占位界面和边界骨架**：没有真实硬件联调、没有合成/真实采样流、没有数据库文件或业务数据、没有算法/告警/报告。所有页面醒目标注“占位界面”。

![主窗口：受测者与设备管理占位页（Qt 实际窗口渲染）](docs/evidence/main-window-subject-device.png)

更多界面证据：[实时脉搏监测占位页](docs/evidence/main-window-monitoring.png)

## 1. 本阶段交付内容

| 步骤 | 交付物 | 位置 |
|---|---|---|
| 1 · G0 软件基线 | 技术选型、分层/线程/数据源边界、G0 概念数据模型、时间/来源/追溯语义 | [docs/architecture.md](docs/architecture.md) |
| 1 · A→B 接口与校准问题清单 | HW-Q-001～026，按优先级列明 A 冻结前必须答复的事实；不猜协议、不代写校准规程 | [docs/requests-to-hardware.md](docs/requests-to-hardware.md) |
| 2 · Qt 项目骨架 | 入口、原生窗口、六导航占位页、数据源/工作线程/服务/存储边界、路径约定 | `src/pulse_monitor/` |
| 2 · 启动与安装脚本 | 本地 `.pydeps/` 依赖安装、启动、bat 包装、无头测试 | `scripts/setup.ps1`、`run.ps1`、`run.bat`、`tests/run-tests.ps1` |
| 2 · 自动验证 | 10 项 `unittest`：UI 六页/导航/无 Web 依赖、工作线程、路径约定 | `tests/`，结果见 [docs/verification.md](docs/verification.md) |

详细的状态与限制见 [docs/verification.md](docs/verification.md)。**后续计划不等于已实现**：真实串口、采样频率确认、校准、合成/回放、SQLite schema/迁移/备份、滤波/心率/质量、真实波形、告警确认、CSV/PDF 均在后续步骤，本阶段没有写这些功能，也没有创建任何数据库。

## 2. 环境与技术基线

| 项 | 选定方案 |
|---|---|
| 平台 | Windows 10/11 x64（实际验证 Windows + Python 3.14.3 x64） |
| 语言 | Python，建议 3.11–3.14 64 位；依赖轮子为 `cp310-abi3` |
| 桌面框架 | **PySide6 6.12.1（Qt 6.12.1）+ Qt Widgets**，`PySide6-Essentials==6.12.1` |
| 样式/绘图 | 原生 Qt Style Sheets、`QPainter`；无 HTML/CSS/JS 界面 |
| 本地数据 | 计划使用标准库 `sqlite3` 的单文件数据库；本阶段只保留路径约定 |
| 报告 | 计划 Qt 原生打印/PDF + CSV；本阶段未实现 |
| 禁止项 | 浏览器前端、Web 服务、网页/WebView 界面或报告、Electron、QWebEngine/QtWebEngine 等网页运行组件 |

只安装 Qt for Python 的 **Essentials** 固定版本（`requirements.txt`），不安装带动 WebEngine 的完整元包或 Addons。运行时导入限于 `PySide6.QtCore`、`QtGui`、`QtWidgets`，测试会 AST 扫描 `src/` 并检查已加载模块确保无网页运行组件/Web 框架。

## 3. 快速开始（Windows PowerShell）

在 `tasks/B-软件/software/`（或迁移后的最终 `software/` 根目录）执行：

```powershell
# 1）准备项目本地依赖（不装到系统 Python 的 site-packages）
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup.ps1

# 2）正常启动原生 Qt 窗口
powershell -NoProfile -ExecutionPolicy Bypass -File .\run.ps1

# 可选：自动打开/关闭窗口的启动冒烟，退出码 0
powershell -NoProfile -ExecutionPolicy Bypass -File .\run.ps1 --smoke-test

# 无显示器/无头自动测试
powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\run-tests.ps1
```

已安装依赖后也可双击/执行 `run.bat`。如果本机已允许脚本执行，可去掉 `-NoProfile -ExecutionPolicy Bypass`。`setup.ps1` 成功时会输出 Python、PySide6、Qt、SQLite 版本自检行（本机：`Python 3.14.3 | PySide6 6.12.1 | Qt 6.12.1 | SQLite 3.50.4`）。

说明：

- 依赖安装到项目目录的 `.pydeps/`（已在 `.gitignore`）；`run.ps1`/测试把它与 `src/` 放入本次进程的 `PYTHONPATH`，不修改系统/用户级环境变量。
- 首次安装需要能访问 PyPI。如默认源慢或被网络重置，可给安装脚本传镜像，例如 `-IndexUrl https://mirrors.cloud.tencent.com/pypi/simple/`；下载的仍是 `requirements.txt` 锁定的官方 PySide6 6.12.1 轮子，安装后用版本自检确认。若 `.pydeps` 被中断损坏，可删除它后重新运行 `setup.ps1`。
- 本机走内部/镜像加速时曾用官方 PyPI 元数据 SHA-256 核对 `pyside6_essentials-6.12.1-cp310-abi3-win_amd64.whl` 为 `b5b31abbf2d5c64e8b756d81b198744ef62b0a3c47f0e33ca87523fdd369a9ea`；依赖声明未改动。
- 测试脚本默认用 Qt `offscreen` 平台，因此不弹窗、也不需要显示器；Windows 上可能看到一条 Qt 的 `FT_New_Face ...` 字体枚举提示，不影响测试结果。正常 `run.ps1` 使用 Windows 原生 Qt 平台插件。
- 在 DSH 的受限文件沙箱下，`.pydeps/` 可能由先前的提升安装产生独立权限；若测试报无法导入 Qt，请在普通 Windows 用户终端/完全权限下运行，项目脚本本身不需要管理员权限、也不修改权限。

## 4. 启动后应看到什么

- 1240×800（最小 1080×720）的原生主窗口，标题“脉搏数据采集与监测系统 · Qt 软件骨架”，左侧深绿导航、右侧浅色内容区。
- 固定六项导航：01 受测者与设备管理、02 连接、采集与校准、03 实时脉搏监测、04 异常告警与确认、05 历史趋势分析、06 报告导出。
- 六页全部是 `QStackedWidget` 中的占位页：每页显示计划承载的能力、**当前边界**、状态“占位界面 · 待实现”与教学声明；没有实时数字、模拟心电波形、患者/设备样例或“已连接/已校准”假象。
- 页面下方全局声明：“本地 Qt Widgets 应用 · 仅用于教学观察，不作为诊断依据 · 当前页面均为占位，不代表已实现功能”。
- 窗口启动仅构造 UI；不打开串口、不连接网络、不创建数据库/数据目录、不启动后台采集线程。`--smoke-test` 在事件循环中自动退出，用于判断能否干净创建/关闭窗口。

## 5. 目录结构

```text
tasks/B-软件/software/
├── README.md                          # 本文件：范围、运行、验证入口
├── requirements.txt                   # PySide6-Essentials==6.12.1（仅此固定依赖）
├── run.ps1 / run.bat                  # 原生窗口启动入口
├── scripts/setup.ps1                  # 安装到 .pydeps + 运行时版本自检
├── src/pulse_monitor/
│   ├── __main__.py / app.py            # python -m pulse_monitor；QApplication 配置；--smoke-test
│   ├── ui/theme.py                     # 原生 QSS 配色/样式表
│   ├── ui/pages.py                     # 六页面真实文案/计划要点/当前边界（数据常量）
│   ├── ui/main_window.py               # 主窗口、侧栏导航、QPainter PulseMark、占位页控件
│   ├── core/paths.py                   # 本地数据目录/库/导出/备份路径约定（不主动创建）
│   ├── datasource/base.py              # DataSource 抽象、SourceKind SIMULATED/SERIAL_DEVICE
│   ├── processing/worker.py            # FunctionWorker + 一次性 WorkerThread 通用边界
│   ├── services/__init__.py            # 占位包（无业务逻辑）
│   └── storage/__init__.py             # 占位包（无数据库逻辑）
├── tests/
│   ├── run-tests.ps1                   # offscreen 无头运行 unittest
│   ├── test_ui_smoke.py                # 六页/导航/无 Web 依赖/状态徽标
│   ├── test_boundaries.py              # 来源抽象、线程跨线程与失败收尾
│   └── test_paths.py                   # 数据路径约定无副作用
└── docs/
    ├── architecture.md                 # SW-G0-ARCH-001 v0.1
    ├── requests-to-hardware.md         # SW-G0-HWREQ-001 v0.1，A 待答复
    ├── verification.md                 # 本次实际验证记录与未验证边界
    └── evidence/*.png                  # 实际主窗口的两页 offscreen 渲染
```

`.pydeps/` 是安装生成物，已忽略；交付源文件不需要包含它。未提交、未推送任何 Git 变更。

## 6. 已实现的行为边界（验收口径）

**已实现并有自动/启动验证**

- 原生 `QMainWindow` + `QStackedWidget` 六页可启动、可关闭；六个导航按钮互斥选中，点击后标题/内容/选中态同步；每页含对应“当前边界”。
- `--smoke-test` 正常退出码 0；正常启动入口与测试入口都使用 `src/pulse_monitor` 的真实包导入，不依赖浏览器/网页服务。
- `SourceKind` 从枚举区分 `SIMULATED` 与 `SERIAL_DEVICE`；`DataSource` 抽象属性和方法未实现即抛 `NotImplementedError`，避免骨架假装已连接或已有数据。
- `WorkerThread` 的一次性任务在独立线程执行并回到属主线程发结果/错误/完成信号；任务异常转成 `failed(str)` 后仍完成，`finished` 后 `is_running()` 安全返回 `False`；同一实例重复 `start()` 被拒绝。
- `core/paths.py` 的默认位置与 `PULSE_MONITOR_DATA_DIR` 重定向可解析；查询路径不创建目录，只有显式 `ensure_data_dir()` 才创建。
- 应用未导入 Web/HTML/浏览器运行依赖；依赖仅为 `PySide6-Essentials==6.12.1`。

**明确未实现（不要当成已完成）**

- A 的 `hardware/protocol/serial-v1.md`、`hardware/docs/calibration.md` 冻结文档与协议解析/校准页面行为；真实串口打开、采样频率查询/设置/ACK/生效、超时重连、设备状态。
- 合成/回放源、采样线程、原始数据持久化、SQLite schema/迁移脚本/索引/种子数据、事务服务、备份/恢复。
- 滤波、心率、信号质量、无效/计算中/接触不良的真实状态机，实时波形/趋势/告警/历史查询。
- 告警规则/确认留痕、校准记录、Qt PDF 汇总、CSV 明细、导出记录。
- 真实硬件联调、负载/断线/长稳/断电恢复，以及任何临床/诊断用途。

## 7. 设计与协作入口

- 软件基线与 G0 草案数据模型：[docs/architecture.md](docs/architecture.md)
- 需要 A 回答的 **HW-Q-001～026**：[docs/requests-to-hardware.md](docs/requests-to-hardware.md)
- 已运行的命令、测试结果与限制：[docs/verification.md](docs/verification.md)
- 任务卡（由 A 维护的输入，不是本目录产出）：[../任务卡.md](../任务卡.md)

当前 G0 关键待确认：A 冻结协议/校准文档并答复 HW-Q；A/B 确认架构草案的选型与数据模型方向。收到并确认前，B 不实现真实串口或编造校准步骤/结果，也不把概念模型表述为已有数据库。

