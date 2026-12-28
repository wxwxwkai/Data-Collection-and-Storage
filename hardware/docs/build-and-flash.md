# A-03｜Arduino IDE 编译、烧录和串口自检

## 只看状态

双击 [PulseStatus.cmd](../tools/PulseStatus.cmd)，默认监听 COM5，其他端口例如 `PulseStatus.cmd COM6`。每秒显示配置频率、采集状态、下一序号、故障和启动号。按 Q 释放端口。工具不发送命令，打开串口可能触发板卡复位。绘图模式暂停状态帧。串口监视器、波形工具和状态工具一次只能开一个。无故障报告不能证明探头接好。

## 查看实时波形

电脑端直接运行 [PulseView.cmd](../tools/PulseView.cmd)，默认使用 COM5，其他端口可传入参数，例如 `PulseView.cmd COM6`。此工具仅连接 PLS00001，支持固件 1.0.0、1.1.0 和 1.2.0。先关掉其他占用端口的窗口。工具以 100 Hz 显示最近 8 秒的原始 ADC 和 7 点移动平均波形，关闭窗口时发送 STOP 并释放端口。

预览工具在本机自动保存原始数据到 `%LOCALAPPDATA%\PulseView\Records`。点击「打开目录」查看文件。「停止保存」只停止写入，重新点击「保存 CSV」会创建新文件。每行包含设备号、固件、启动标记、序号、设备微秒时刻、原码和端点标志。文件包含个人采样数据，按需保管。此工具不写入主程序数据库。

[预览算法](../tools/PulseAnalysis.cs)独立于 Qt 主程序。连续积累 600 点后，每 10 点对平滑信号去基线并筛选主峰。以黄色点标出的首末主峰的设备时间差计算每分钟脉搏次数。质量依据幅度、噪声、周期一致性和峰形分级，估算范围 40～200 次/分钟。信号不足时显示横线。短时低幅、削顶、突变、丢样或断流会使分析重新预热。固件无接触标志，规律遮光或运动仍可能造成误判。结果仅供教学，不能用于诊断或替代 SQ-01 验收。

烧录 1.1.0 或 1.2.0 后也可直接用 Arduino IDE 1.8.19。先关掉电脑端波形窗口，选择设备端口，按 Ctrl+Shift+L 打开串口绘图器，选择 115200 和「换行符」。发送 `@PLOT` 开始，发送 `@NORMAL` 退出后再关闭绘图器。若正式采集正在进行，先从原程序停止。绘图器若保留旧协议字段导致坐标压缩，保持绘图模式重新打开窗口，若开串口触发复位则再次发送 `@PLOT`。

工程入口为 [PulseMonitor.ino](../firmware/PulseMonitor/PulseMonitor.ino)，保留同目录的 PulseProtocol.h、PulseTransport.h、PulseLink.h。目标为经典 ESP32-WROOM-32 系列，协议见[串口 v1](../protocol/serial-v1.md)。固件 1.2.0 已交叉编译，未实板烧录或测量。

## 经典蓝牙 SPP（仅 1.2.0，待实测）

1. 上电默认使用 USB，保留原来的 COM5 入口。蓝牙模式也需要稳定供电。请先核实板上 BOOT 键接 GPIO0、按下为低电平。
2. 退出绘图并停止采集，关闭 USB 串口窗口。等固件正常启动后，长按 BOOT 至少 2 秒再松开。不要同时按 EN，也不要按住 BOOT 上电。
3. 在受控环境中用 Windows 配对 `Pulse-PLS00001`。设备名随 NVS 编号变化。120 秒内未建立 SPP 连接会返回 USB。配对不等于已打开串口，若系统探测连接后立即关闭，需重新长按 BOOT。
4. 双击 [PulseBluetooth.cmd](../tools/PulseBluetooth.cmd)，选择对应设备的**传出** COM 口，再点「连接并采集」。列表显示全部串口，不自动试连。也可运行 `PulseView.cmd COM8`，其中 COM8 仅为示例。只看状态可用 `PulseStatus.cmd COM8`。两者一次只开一个。
5. 退出波形工具将尝试 STOP。若系统仍保持连接，长按 BOOT 2 秒强制结束蓝牙会话并恢复 USB。再次使用蓝牙需重新开放。切换期间不要打开 USB 串口，避免驱动触发复位。

配对采用无输入输出的 SSP，没有屏幕比对码和应用层身份认证。只在可信环境中短时开放，首个建立 SPP 的客户端占用本次会话。出现陌生连接时长按 BOOT 退出。请勿在公共环境传输个人数据。

## 一、Arduino IDE 选板与验证

1. 用「文件 → 打开」选择工程入口。已安装的环境为 Windows 商店版 Arduino IDE 1.8.19 和 Espressif Systems 的 esp32 4.0.0。无需另装 PulseSensor 库。新环境按[乐鑫安装指南](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)添加稳定版开发板索引并从开发板管理器安装相同版本。工程使用开发板包内置 Preferences、esp_timer、esp_random 和 esp_adc 单次采样驱动。
2. 在「工具 → 开发板」选择 esp32 下的 **ESP32 Dev Module**（esp32:esp32:esp32）。确认底部状态栏显示此板。编译基线为默认 4 MB 分区、调试级别 None。烧录前核实实物容量。若菜单有 Erase All Flash Before Sketch Upload，保持 Disabled。
3. 首块板预分配 PLS00001，首次运行时写入 NVS 的 pulse/dev。首次给另一块板烧录前，按登记表替换 firstDevice，使用 PLS 加五位数字。已存在的编号优先，改常量无法覆盖。读写失败或格式非法时拒绝业务命令并返回 DEVICE。不得为改号直接擦除整板。
4. 单击左上角「验证」或按 Ctrl+R。编译无需连接板卡。若提示找不到 esp_adc/adc_oneshot.h，检查选板和开发板包版本。CLI 等效验证命令为 `arduino-cli compile --fqbn esp32:esp32:esp32 hardware/firmware/PulseMonitor`，从仓库根目录执行，CLI 需能发现相同的已安装开发板包。商店版 IDE 的 ArduinoData 目录可能与 CLI 默认目录不同。

## 二、上传和恢复

1. 上传会覆盖板上应用。核对目标板和原有程序，先断开探头，用支持数据传输的 Micro-USB 线连接裸板。按插拔前后差异选择 USB 转串口设备（本机曾枚举为 CP210x），不选蓝牙串口。若没有新端口，检查线材、USB 接口和设备管理器中的驱动。
2. 关闭占用串口的软件，上传速度先选 115200，点击「上传」。若停在 Connecting，确认板型和端口，按住 BOOT，短按 EN 后释放 EN，开始写入再松开 BOOT。上传完成后如未启动，松开 BOOT 并短按 EN。禁止写入期间拔线。
3. 若反复重启，先断电，移除外部接线，核对板型、供电和 Flash 设置，再重新上传已验证工程。恢复旧版本须使用留存的原始工程及匹配参数。复位后应回到停止、100 Hz、序号 0，新 boot、原 dev。断开串口监视器不保证停止，结束前主动发 STOP。

## 三、串口监视器

打开「工具 → 串口监视器」，波特率 **115200**，行尾选 **换行符（仅 LF）**。逐行粘贴下列命令，勿输入引号、空格或字面量反斜杠 n。每次收到应答再发下一条。初始每秒应有 S，未启动时无 D。

| 操作 | 完整输入 | 预期 |
|---|---|---|
| 查询身份 | `@C,1,1,HELLO*C470` | I 返回编号、启动标记、1.2.0、100、0 和微秒时刻 |
| 配置 50 Hz | `@C,1,2,RATE,50*B0DF` | A 含 RATE,50,0,0 |
| 启动 | `@C,1,3,START*E052` | A 后出现 D，相邻时刻约差 20000 µs |
| 运行中改为 100 Hz | `@C,1,4,RATE,100*E1F7` | A 指明切换序号，此后间隔约 10000 µs |
| 非法频率 | `@C,1,5,RATE,99*D530` | N 返回 RANGE，维持 100 Hz |
| 再查配置 | `@C,1,6,HELLO*DD34` | I 显示 100、1 |
| 停止 | `@C,1,7,STOP*422E` | A 后停止 D，S 继续 |

若只有 S，检查行尾、大小写和 CRC。开串口可能触发复位。复位后重新握手，不复位时核对当前状态。同一请求编号只能原样重发，改变内容需换号并重算 CRC。裸板悬空引脚的数值没有脉搏意义。通过[接线核验](wiring.md)后才能按[校准规程](calibration.md)开展教学检查。退出串口监视器后再连接 B 的软件。

## 四、实现与复测

- 以启动后单调微秒时钟维护绝对采样期限。GPIO34 使用 ADC1 通道 6、12 位、最大衰减档。读取错误不发 D。没有接触检测，探头拔掉时 ADC 仍可能读出数值。
- 主循环每轮最多收 32 字节，按串口剩余可写空间发送。8 个帧位中为状态和应答留出空间，队列拥塞时按协议报告丢样，最后一个位置优先允许 STOP，其他新命令返回 BUSY。实际抖动、UART 吞吐与 USB 复位行为须实板验证。
- Windows PowerShell 在仓库根目录执行以下命令，复测与固件共用的协议及调度逻辑。测试输入全部为 SIMULATED，不访问任何 COM 口。

```powershell
g++.exe -std=c++17 -Wall -Wextra -Werror -pedantic hardware/tests/firmware_test.cpp -o "$env:TEMP\pulse-test.exe"
if ($LASTEXITCODE -eq 0) { & "$env:TEMP\pulse-test.exe" }
```

[本次验证记录](../tests/firmware-verification.md)
