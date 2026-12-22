# 步骤 1–2 实现与验证记录

| 项目 | 内容 |
|---|---|
| 验证日期 | 2026-12-22（Asia/Shanghai） |
| 工作目录 | `C:\Users\17331\Desktop\Data-Collection-and-Storage\tasks\B-软件\software` |
| 验证平台 | Windows x64，Windows PowerShell 5.1 启动脚本；Python 3.14.3 x64 |
| 依赖 | `PySide6-Essentials==6.12.1`、`shiboken6==6.12.1`，安装至项目本地 `.pydeps/` |
| Qt / SQLite | Qt 6.12.1 / SQLite 3.50.4（仅标准库版本自检，未建数据库） |
| 当前结论 | 步骤 1 的基线/接口问题清单文档已写入；步骤 2 骨架**实际启动成功、10 项测试通过**；无真实硬件或业务流程验证 |

## 1. 依赖安装与完整性

- 依赖目标：`python -m pip install --disable-pip-version-check --only-binary=:all: --upgrade --target .pydeps --requirement requirements.txt`（由 `scripts/setup.ps1` 封装）。
- 首次默认 PyPI 单连接下载在约 82 MB 大轮子上出现重置，后由临时并行续传方式从镜像取回同一官方轮子，并用 PyPI 6.12.1 元数据的 SHA-256 核对成功：
  `pyside6_essentials-6.12.1-cp310-abi3-win_amd64.whl`
  大小 `81906382` 字节；SHA-256 `b5b31abbf2d5c64e8b756d81b198744ef62b0a3c47f0e33ca87523fdd369a9ea`。临时下载脚本/残留已删除；`.pydeps/` 保留供直接运行，已忽略。
- `scripts/setup.ps1` 自检实际输出（最终版本在 `.pydeps` 已有固定依赖上再次运行成功，退出码 0）：

```text
[setup] Installing pinned binary-only runtime requirements into ...\software\.pydeps
...
Successfully installed PySide6-Essentials-6.12.1 shiboken6-6.12.1
[setup] Python 3.14.3 | PySide6 6.12.1 | Qt 6.12.1 | SQLite 3.50.4
[setup] Ready. Start with: powershell -NoProfile -ExecutionPolicy Bypass -File .\run.ps1
```

说明：自检时安装了固定版本，没有改动全局 site-packages；控制台在旧代码页显示中文路径时可能乱码，不影响退出码/安装位置。

## 2. 原生 Qt 启动冒烟

命令（项目根目录）：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\run.ps1 --smoke-test
```

实际结果：**退出码 0**，标准输出：

```text
SMOKE_OK: PulseMonitor Qt window opened and closed cleanly.
smoke_exit=0
```

`--smoke-test` 不是空壳脚本：它调用真实 `create_application()` 与 `MainWindow()`，使用 Windows 的 Qt 原生平台插件显示窗口，进入事件循环约 800 ms 后 `QApplication.quit()` 正常退出。该步骤未打开串口/网络，未创建数据文件。

## 3. 自动测试（无头）

命令：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\run-tests.ps1
```

最终结果：**Ran 10 tests ... OK**，退出码 0（耗时约 0.36 秒；不同机器略有浮动）。覆盖：

| 测试模块 | 数量 | 断言要点 |
|---|---:|---|
| `test_boundaries.py` | 4 | `SourceKind` 明确枚举；`DataSource` 未实现即 `NotImplementedError`；`WorkerThread` 在独立线程返回结果并正确收尾；任务异常转换为 `failed` 且仍 `finished`；重复 `start()` 被拒；`finished` 后 `is_running()==False` |
| `test_paths.py` | 2 | 默认路径末尾 `PulseMonitor`；环境变量重定向可解析；查询路径不创建目录；`ensure_data_dir()` 才创建（临时目录在验证环境可用） |
| `test_ui_smoke.py` | 4 | `MainWindow` 原生可见、六页唯一/初始页正确；逐次点击六个导航按钮后选中唯一、堆栈索引、标题、`objectName`、边界文案均正确；`sys.modules` 与 AST 检查无 Web/浏览器运行组件，`requirements.txt` 只固定 `PySide6-Essentials==6.12.1`；全局占位徽标与各页状态可见 |

实际测试输出中的测试名称均为 `... ok`；只有 Qt offscreen 字体插件在 Windows 上枚举系统字体时打印一条 `FT_New_Face failed with index 0 : 2` 提示（并非测试错误，渲染仍正常；见第 4 节）。

### 验证发现并已修复的问题

第一轮无头测试捕获：`WorkerThread._on_thread_finished()` 原先对 `QThread` 调用 `deleteLater()`，待完成信号之后的 `is_running()` 访问已删除的 C++ 对象会抛 `RuntimeError: libshiboken: Internal C++ object (PySide6.QtCore.QThread) already deleted`。已改为 QThread 作为 `WorkerThread` 的子对象随包装器释放，不提前删除；同时增加一次性 `_started` 约束并补测试 `with self.assertRaisesRegex(RuntimeError, "one-shot"): worker.start()`。修复后 10 项全部通过。

## 4. 界面证据与查看方式

- [主窗口：受测者与设备管理](evidence/main-window-subject-device.png)
- [主窗口：实时脉搏监测](evidence/main-window-monitoring.png)

这两张图由**真实 `MainWindow` 控件**在 Qt `offscreen` 平台显示后，经 `QWidget.grab()` 保存为 1240×800 PNG；不是外部设计稿、手绘示意或网页截图，也不来自假数据。首次离屏渲染因 offscreen 插件没有加载到 Windows 中文字体显示方框，指定 `QT_QPA_FONTDIR=C:\Windows\Fonts` 后重新由真实窗口渲染，已人工查看确认中文、导航选中态、占位徽标、卡片与页脚正常；`tests/run-tests.ps1` 在 Windows 下自动为测试进程设置该字体目录，该临时渲染脚本已清理。

肉眼检查确认：左栏六项导航、选中态绿色描边/高亮、右侧两页标题/计划要点/当前边界/占位徽标与底部教学声明均清晰可见；没有实时数值/波形/设备连接假象。

## 5. 尚未验证 / 不在步骤 1–2 范围

- 没有在真实硬件上联调，没有实现/测试真实串口或校准（A 冻结文档尚不可读，清单见 `requests-to-hardware.md`）。
- 没有真实采样、合成/回放、滤波/心率/信号质量、告警、SQLite schema/迁移/存储/备份、CSV/PDF、导出、断线重连/长稳；相应目录仅占位或未建，**不应引用本记录作为这些功能的验收证据**。
- 未进行实机桌面人工鼠标漫游；Qt 自动测试用按钮 `click()` 切换六页，原生 Windows 平台另由 `--smoke-test` 验证创建/关闭入口。界面截图为真实控件离屏渲染，并非对 Windows 桌面屏幕的截图。
- 未执行 Git commit/push 或迁移到最终 `software/` 根；当前交付位置按用户指示暂存 `tasks/B-软件/software/`。

## 6. 环境备注

- Windows PowerShell 默认执行策略禁止直接运行 `.ps1`，因此文档命令用 `powershell.exe -NoProfile -ExecutionPolicy Bypass -File ...` 仅对本次进程绕过策略，不改系统策略。
- 本会话 DSH 的受限文件沙箱中，早期 Python `venv/ensurepip` 与 pip 系统临时目录出现权限拒绝；最终改为项目内 `.pydeps/` 安装并清理失败的 `.venv/`、`.tmp-bootstrap/`。此外 pip 在完全权限模式安装后的 `.pydeps/PySide6` 目录对 DSH 受限进程不可读，权限诊断确认并非缺少当前用户写权限、未修改任何 ACL；最终测试与启动在完全权限的同一用户会话下完成。该限制是 DSH 沙箱环境问题，正常 Windows 用户终端不需要管理员或修改 ACL。

