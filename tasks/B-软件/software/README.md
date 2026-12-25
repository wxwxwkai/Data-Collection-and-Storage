# 脉迹 PulseLab · C++/Qt 桌面骨架

教学脉搏监测项目的原生桌面客户端。本仓库的软件基线是 **C++17 + Qt 6 Widgets + CMake**，不使用 Web、HTML 视图或 Python 运行时。

> 当前完成到《[软件任务卡](../任务卡.md)》**步骤 02：建立 C++/Qt 工程骨架**。六个页面是可编译、可启动、可导航的界面预览，不是步骤 03–13 的业务功能成品。所有尚未接入的操作只显示“将在后续实现步骤接入”的提示，不产生、不保存、不上传数据。

## 当前界面

| 顺序 | 原生 Qt Widgets 页面 | 本步预览 |
|---:|---|---|
| 01 | 受测者与设备管理 | [01-subject-devices.png](docs/previews/01-subject-devices.png) |
| 02 | 连接与校准 | [02-connection-calibration.png](docs/previews/02-connection-calibration.png) |
| 03 | 实时脉搏监测 | [03-monitoring.png](docs/previews/03-monitoring.png) |
| 04 | 异常告警 | [04-alerts.png](docs/previews/04-alerts.png) |
| 05 | 历史趋势分析 | [05-history.png](docs/previews/05-history.png) |
| 06 | 报告导出 | [06-report.png](docs/previews/06-report.png) |

预览由真实的 `MainWindow` 和六个 `QWidget` 页面渲染，不是网页截图或设计稿。空档案、待连接、等待测量、未配置规则等状态均明确标示；静态装饰曲线标为“示意 · 尚未采样”。

## 环境与实测基线

本工作区已用以下原生工具链完成构建与测试：

| 项目 | 实测值 |
|---|---|
| 系统 | Windows 11 x64 |
| 编译器 | MSVC 19.52.37032.0（Visual Studio 18 2026，x64） |
| Qt | 6.8.3，`msvc2022_64`，Widgets / Svg / Sql / PrintSupport / Test |
| CMake 生成器 | Visual Studio 18 2026，含 CMake 工具 |
| SQLite（Qt 驱动运行时探测） | 3.49.1 |

工程只查找 Qt 的 `Core Gui Widgets Svg Sql PrintSupport Test` 组件，不链接 Qt WebEngine、WebView、QML 或网络模块。Qt 的 SQL 驱动可用性由测试中的内存连接探测；主程序不打开数据库。

### 准备 Qt

当前工作目录已放置供本机验证的 Qt 6.8.3；它与构建输出、工具目录一起被忽略，不进入版本库。换到另一台机器时，安装 Qt 6.8 MSVC 2022 64-bit（包含上述模块），然后在执行构建脚本的同一个命令窗口中设置根目录：

```cmd
set "PULSELAB_QT_DIR=C:\Qt\6.8.3\msvc2022_64"
```

脚本默认找 `software\.qt\6.8.3\msvc2022_64`。若 Visual Studio 的 CMake 不在 PATH，可设置 `PULSELAB_CMAKE` 为完整的 `cmake.exe` 路径。依赖准备只需一次；配置、构建、运行、测试不下载包、不访问网络，也不调用 Python。

## 构建、运行与测试

以下命令均在 `software` 目录的 Windows 命令提示符中执行。`.cmd` 入口会调用 PowerShell 脚本，并把 Qt 的 `bin` 和 `plugins` 临时加入子进程环境，不修改系统环境变量。

```cmd
REM 从干净的 build\windows 生成正式构建树；已有构建树时也可重新配置
scripts\configure.cmd

REM Release 是默认配置；生成 PulseLab 和测试/预览工具
scripts\build.cmd
scripts\build.cmd -Configuration Debug

REM 启动实际桌面窗口
scripts\run.cmd
scripts\run.cmd -Configuration Debug

REM 先构建 tst_ui_smoke，再运行 CTest；测试使用 Qt offscreen 平台
scripts\test.cmd
scripts\test.cmd -Configuration Debug

REM 构建并运行原生预览捕获工具
scripts\capture.cmd
```

`build.cmd -Clean` 会向 CMake 传 `--clean-first`。需要彻底重建时，关闭程序后删除被忽略的 `build\windows`，再运行 `scripts\configure.cmd`。只重新构建一个目标可运行 `scripts\pulselab.ps1 -Action build -Target PulseLab`。

也可直接使用预设；使用前把 `<Qt 根目录>` 换成实际路径：

```cmd
cmake --preset windows -DCMAKE_PREFIX_PATH="<Qt 根目录>"
cmake --build --preset windows-release
ctest --preset windows-release
```

默认输出：

- 应用：`build/windows/bin/Release/PulseLab.exe`（Debug 位于 `bin/Debug`）。
- 冒烟测试：`build/windows/bin/Release/tst_ui_smoke.exe`。
- 预览工具：`build/windows/bin/Release/pulse_preview_capture.exe`。

直接双击开发目录中的 exe 可能找不到 Qt DLL；开发时用运行脚本，分发时应另行用 `windeployqt` 打包。当前交付是源码工程和开发运行入口，不是独立安装包。

## 工程分层

| 模块 / 目标 | 位置 | 本步职责 |
|---|---|---|
| `PulseLab` | `src/main.cpp` | 桌面进程入口，加载主题和主窗口 |
| `pulselab_ui` | `src/ui/` | 主窗口、侧栏导航、设计系统组件、六页原生界面 |
| `pulselab_services` | `src/services/` | 服务目录描述，供骨架记录模块边界 |
| `pulselab_domain` | `src/domain/` | 命名空间、模块描述和类型占位 |
| `pulselab_storage` | `src/storage/` | 存储边界占位；未创建业务表、未开启业务数据库 |
| `pulselab_datasource` | `src/datasource/` | 数据源边界占位；未打开串口，未编写 ESP32 采集协议 |
| `pulselab_processing` | `src/processing/` | 信号处理边界占位；未实现滤波或心率算法 |
| `tst_ui_smoke` | `tests/tst_ui_smoke.cpp` | 原生冒烟与边界检查，使用 Qt Test |
| `pulse_preview_capture` | `tests/preview_capture.cpp` | 独立开发工具，把六个实际页面抓取为 PNG；不链接进应用 |

主窗口在 `QStackedWidget` 中装配六个页面，侧栏按钮真正切换页面。这里只建立后续开发所需的边界，业务实现仍必须按任务卡 03 及以后步骤完成，不能把占位类当成已经完成的数据库、采集或算法模块。

## 测试覆盖与最近结果

`tst_ui_smoke` 当前有 8 个 Qt Test 检查项，经 CTest 注册为 `pulse_ui_smoke`：

- 创建真正的 `QMainWindow`，断言六个原生页面、导航按钮、品牌资源存在。
- 用真实按钮点击逐一访问六页，而不是只调用页面索引。
- 点击每页的主预览操作，断言只出现明确的后续步骤提示。
- 断言没有 WebView、HTML/脚本视图或伪造的测量数字；占位短横线允许但必须处于占位状态。
- 通过实际 Qt SQL 驱动的内存连接读取 SQLite 版本，不创建磁盘数据库。
- 关闭窗口后主窗口正常析构且没有外部持有，页面内没有业务线程，应用不保留数据库连接。
- 在测试清理阶段移除测试数据库连接。

本次交付前从全新构建树验证：

| 验证 | 结果 |
|---|---|
| `scripts\configure.cmd` | 干净配置成功，MSVC x64、Qt 6.8.3，生成 `build/windows` |
| `scripts\build.cmd`（Release） | `PulseLab.exe`、测试和捕获工具全部构建成功 |
| `scripts\build.cmd -Configuration Debug` | Debug 应用、测试和捕获工具全部构建成功 |
| `scripts\test.cmd`（Release） | CTest `1/1 Passed`，约 2.2 秒 |
| `scripts\test.cmd -Configuration Debug` | CTest `1/1 Passed`，约 6.8 秒 |
| `scripts\capture.cmd` | 写出六张真实 Qt 预览，目录内 PNG 计数为 6 |
| 原生应用启动 | 实际窗口“脉迹 PulseLab · 教学脉搏监测”创建并响应；发送窗口关闭消息后退出码为 0 |

在本机 Qt offscreen 测试环境打印 `QFontDatabase: Cannot find font directory` 警告，但测试不依赖该目录且全部通过；原生 Windows 捕获的界面中文字完整显示。PNG 由本机 200% 显示缩放捕获，实际文件为 2880 × 1800 物理像素，逻辑布局尺寸为 1440 × 900。

## 本步明确未做

- 不建业务数据库、不写迁移或表结构，不备份恢复、不导出真实报告。
- 不登记真实受测者，不采集身份证号、病历或人脸；界面只有教学假名与必要观察信息的占位说明。
- 不连接真实 PulseSensor / ESP32，不打开 COM 口、不发送命令、不接收采样。
- 不实现校准、模拟采样回放、滤波、心率/信号质量算法、阈值告警或历史聚合。
- 不显示伪造心率、SpO₂ 或其他生命体征，不把教学预览表述为医疗诊断。

步骤 01 的口径与设计文档仍在 `docs/`：[架构边界](docs/architecture.md)、[数据字典](docs/data-dictionary.md)、[待硬件确认事项](docs/requests-to-hardware.md)、[需求追踪](docs/requirements-traceability.md)。旧 Python/PySide6 入口已停止随本工程交付；本目录不再有 Python 应用、依赖清单或测试入口。
