# 步骤 06｜信号处理核心验收

- **状态**：步骤 06 的纯算法库、样例和自动测试已经完成；**界面 3 仍是无业务的预览页**，步骤 07 才把本库接入实时界面和 SQLite 结果落库。本步骤不新增迁移，模式仍为 **v4（15 张表、17 个显式索引、4 个内嵌迁移）**。
- **技术边界**：`pulselab_processing` 是独立、线程受限、可复算的 C++17 库，使用固定参考规则，不读取界面控件、数据库、文件或串口，也不引入 Python/Web。
- **定位**：只对合成/去标识的 ADC 数据做教学工程验证。下面的阈值是针对本工程模拟器与合成测试信号校准的**参考实现口径**，不是医疗器械算法，不宣称临床准确，也不用于诊断。

## 1. 输入、输出与版本

入口在 `src/processing/signal_processor.h/.cpp`，旧 `src/processing/signal_processing.*` 只是既有目录描述符占位，不是算法。算法版本常量为：

```cpp
inline constexpr char kSignalAlgorithmVersion[] = "PulseLab.PPG.Reference/1.0.0";
```

- 输入 `AdcSample`：`sourceSeq`（源端递增序号）、`sampledAtUtcMs`（源时间戳）、`rawAdc`（原始 12 位 ADC 整数，期望范围 0–4095）、`contactGood`（源端显式接触状态）。算法不缩放、不覆盖原始值；`rawAdc` 原样写入每条 `ProcessingResult`。
- 上下文 `ProcessingContext`：冻结的 `configSnapshotId`、`configVersionNo` 和完整的 `AcquisitionConfig`。`SignalProcessor::create(context, error)` 先复用 `validateAcquisitionConfig`，并要求两个快照标识均为正；标识由调用方给出，纯算法不查询数据库。后续适配器必须传入真实已保存的快照身份。
- 输出 `ProcessingResult`：当前源样本身份与原始值、滤波值 `filteredAdc`、心率读数、信号质量、两个来源窗口、算法版本、快照 ID/版本及完整配置副本。`bpm` 是 `std::optional<double>`，**只有 `Valid` 才有数值**；`Calculating`/`Invalid` 不输出数字或默认心率。
- 同一冻结上下文和同一原始样本序列重复运行须得到相同滤波、诊断数值、心率、状态和窗口；时间戳只取自输入，不取系统时钟。改配置须创建新上下文/处理器，不能重释同一旧结果。

## 2. 配置校验与窗口

配置来自步骤 05 的不可变 `config_snapshots`；步骤 06 不另建配置副本。处理器使用已通过领域校验的 `AcquisitionConfig`，无效配置、缺少正快照 ID/版本或分析窗不足 2 个样本时 `create` 返回空并给出中文原因。

| 配置 | 约束（非法值会被拒绝） | 默认 |
|---|---|---|
| 采样率 | 25–250 Hz | 100 Hz |
| 滤波方法 | `NONE`、`MOVING_AVERAGE`、`MOVING_MEDIAN` | 移动平均 |
| 滤波窗口 | `NONE` 固定 1；平均/中值为 3–51 的奇数 | 5 |
| 心率计算窗 | 4000–30000 ms | 8000 ms |
| 心率上下限 | 下限 ≥30、上限 ≤240 bpm，上下限差 ≥20 | 50 / 180 bpm |

分析窗样本数 `N = round(hrWindowMs × samplingRateHz / 1000)`，整数实现为 `(ms × Hz + 500) / 1000`。默认 `8000 ms × 100 Hz` 得 `N=800`。滤波窗 `W` 由配置确定（`NONE` 为 1）。

## 3. 因果滤波与预热/缺段

滤波按样本到达顺序计算，**只用当前和过去样本**；原始值留在结果与历史中，不写回原始流。

- `NONE`：`filteredAdc = rawAdc`。
- `MOVING_AVERAGE`：当前样本和最多前 `W-1` 个样本的算术平均。窗未满时对当前已有样本求平均，不补零。
- `MOVING_MEDIAN`：对当前窗内最多 `W` 个原始整数求中值；奇数个取中间值，偶数个取两个中间数的平均。窗未满时同样只用已有样本。

`filterWindow` 指向本次滤波实际使用的原始样本闭区间；`analysisWindow` 指向分析历史尾部（满窗后正好 `N` 个）。两个窗口都记录首尾 `sourceSeq`、首尾源时间戳和 `sampleCount`，便于按源序号回查原始样本。滤波窗在预热阶段小于 `W`，分析窗在预热时小于 `N`。

- **正常启动预热**：分析历史少于 `N` 时，心率 `Calculating`、原因 `COLLECTING`，质量 `Unknown`（`UNKNOWN`）、问题仅 `COLLECTING`，诊断数值为零/不完整，无 BPM。滤波和来源窗口仍逐样本输出。
- **缺段/不连续恢复**：`noteGap()` 或下一相邻样本不连续会清空滤波与分析部分历史，不插值、不补零。清空后的新历史未满 `N` 时，心率直接 `Invalid`、原因 `DATA_GAP`，质量 `Unknown`、仅 `DATA_GAP`，无 BPM；必须积累完整的新连续窗后才重新评估。若最后一个样本仍处于恢复窗内，即使之前曾有效也输出 `Invalid/DATA_GAP`。
- **不连续判定**：`sourceSeq != 前一序号 + 1`，或 `sampledAtUtcMs` 的间隔与 `1000/采样率` 的差绝对值超过 `1.01 ms`（适应毫秒整数取整），就视为缺口。`noteGap()` 连续重复调用在下一个有效样本前无额外影响。
- `reset()` 回到空流、清除恢复/上一时间状态并重置 `resultIndex`；`noteGap()` 不清 `resultIndex`，它只重置数据历史。

## 4. 参考算法口径（版本 1.0.0）

设计目标是把原始 ADC 变成可解释结果，并避免在过弱、噪声、接触不良或缺段时“硬算”一个心率。以下均只用当前连续分析窗。

### 4.1 去趋势与幅度

对滤波结果用半径 `R = max(1, samplingRateHz)` 个样本（约 1 秒）的居中滑动均值估计慢基线；窗口边缘只对窗内实际存在的相邻样本求平均。`ac[i] = filtered[i] - baseline[i]`，`acRms = sqrt(mean(ac[i]²))`。去趋势仅用于估计和评分，不改写输出 `filteredAdc`。

原始粗糙度独立衡量：对尚未套用可选滤波的 `rawAdc` 做同样的独立去趋势得到 `rawAc`，计算二阶差分 RMS `d2Rms = sqrt(sum((rawAc[i+1]-2rawAc[i]+rawAc[i-1])²)/(N-2))`（下标从 1 到 N-2），`noiseRatio = d2Rms / rawAcRms`（原始 AC RMS≤1e-9 时为 0）。这样可以防止很宽的平滑窗掩盖采集噪声。

### 4.2 波峰、节律与心率

1. 在滤波后的 `ac` 上取局部峰：内部点 `i=1..N-2`，`ac[i] > 0.52 × max(ac)`，严格高于左邻且不低于右邻。
2. 不应期 `floor(60 × samplingRateHz / hrUpperBpm)` 个样本；不应期内出现更高候选峰时替换最近峰，否则丢弃。
3. 相邻峰距（样本数）构成节律间隔。平均间隔 `meanInterval`；间隔相对平均值绝对偏差的中位数记 `MAD`（偶数个时参考实现取排序后的上中位），`rhythmConsistency = clamp(1 - 2×MAD/meanInterval, 0, 1)`。
4. 若存在间隔，`estimatedBpm = 60 × samplingRateHz / meanInterval`；无间隔则不估计。估计值与配置上下限比较时使用 `0.01 bpm` 的数值容差。

### 4.3 问题时序、质量分与有效性

在完整分析窗上按下列顺序列出问题（同一原因只记一次）：

1. 窗内任一 `contactGood=false` → `CONTACT_LOST`。
2. `rawAdc ≤ 0` 或 `rawAdc ≥ 4095` 的样本数 **超过** `N×2%` → `SATURATION`。
3. `acRms < 6` → `NO_SIGNAL`；否则若 `acRms < 24` → `WEAK_SIGNAL`。
4. `noiseRatio > max(0.65, 0.55 + 25/samplingRateHz)` → `EXCESSIVE_NOISE`。
5. 没有相邻峰间隔 → `FEW_BEATS`；否则若 `rhythmConsistency < 0.60` → `IRREGULAR_RHYTHM`；若有估计且超出 `[hrLowerBpm-0.01, hrUpperBpm+0.01]` → `RATE_OUT_OF_BOUNDS`。
6. 若上面均未触发但综合分 `< 60` → `LOW_QUALITY`。

综合分（0–100，先计算再加问题惩罚）：

```text
score = clamp(acRms / 120, 0, 1) × 25
      + clamp(1 - noiseRatio / noiseLimit, 0, 1) × 35
      + rhythmConsistency × 40
```

- 若存在问题：`score = min(score, 29)`，等级 `Unacceptable`（`UNACCEPTABLE`），消息用“；”连接所有问题中文标签。
- 若没有问题：`score ≥ 80` → `Good`（`GOOD`，良好）；否则 → `Fair`（`FAIR`，可接受）。`Poor` 枚举保留为后续扩展，当前版本不产生该等级。
- **心率仅在没有问题且有估计值时 `Valid`**，`issue=NONE`。任何问题都使心率 `Invalid`，`issue` 取问题列表第一项，消息对应中文原因。`NoSignal`、`ContactLost` 等无效结果都不给 BPM；质量分和诊断数值只作为工程解释，不能拿来触发错误告警或伪造心率。步骤 07 接入时应只把 `Valid` 心率作为有效心率展示。

`SignalQuality::acceptable()` 仅在 `Good`/`Fair` 时为真；`Unknown` 和 `Unacceptable` 均不可接受。问题代码与中文标签：

| key | 含义 | 典型触发 |
|---|---|---|
| `COLLECTING` | 采集预热中，等待完整分析窗 | 正常启动未满 `N` |
| `DATA_GAP` | 数据缺段，等待连续完整窗后重新评估 | `noteGap`、序号/时间不连续且新窗未满 |
| `CONTACT_LOST` | 接触状态异常 | 源样本显式接触失败 |
| `SATURATION` | 原始 ADC 饱和或削顶 | 边界值超过窗的 2% |
| `NO_SIGNAL` | 无有效脉搏信号 | 滤波后去趋势 AC RMS 很弱 |
| `WEAK_SIGNAL` | 脉搏信号过弱，疑似接触不良 | 弱幅度但仍非平线 |
| `EXCESSIVE_NOISE` | 高频噪声过大 | 原始二阶差分粗糙度比超限 |
| `FEW_BEATS` | 有效周期不足，无法估计心率 | 没有可用的相邻峰距 |
| `IRREGULAR_RHYTHM` | 节律一致性不足 | 峰距离散 |
| `RATE_OUT_OF_BOUNDS` | 估计心率超出已配置上下限 | 由配置决定，不能绕过 |
| `LOW_QUALITY` | 综合信号质量不足 | 无单项问题但分数 <60 |
| `NONE` | 无异常（有效结果） | 无问题且估计有效 |

## 5. 边界、容差与限制

- 输入假定是 12 位 ADC 原始整数。算法不做物理电压/血氧换算；等于或越过 0/4095 的削顶会按饱和处理并保留原值。典型有效动静态为生成源的正常静息/较快脉搏；噪声、接触不良、无信号和缺段应给无效/恢复状态，而不是数字。
- 预热边界：第 `N` 个连续样本起才可能输出数值；默认静息波形在 800 个样本上得到 10 个波峰并 `Valid≈72 bpm`，较快的合成信号在第一完整窗即可有足够波峰。低心率时一个窗可能不足多个峰，`FewBeats` 是正常安全保守行为，不能把它当算法错误强行补数。
- 已知心率正弦测试的容差：配置范围内低/高边界 30/240 bpm 及采样率 25/250 Hz 时均要求 `Valid`、可接受，且绝对误差 `≤2.0 bpm`，同时不能越过所配上下限。默认模拟正常静息和较快场景分别在 `±1.0`、`±1.5 bpm` 容差内验证（见下表）；不要把不同测试的容差混为一谈。
- 本版本只估计心率，不做 SpO₂、血压、HRV、心律失常诊断、运动伪影分类或临床校准；峰值/阈值/噪声权重是面向合成数据的工程判据，对真实传感器、不同佩戴压力和人群需要另行验证，不能宣称临床准确。
- 不连续数据永远不会被插值后继续当同一窗；恢复需要完整新窗。极宽平滑可能改变波形和峰值但不会屏蔽原始噪声指标；真实采集必须继续保留原始样本，本库不修改滤波前的值。
- 算法版本固定写入每条结果。修改公式、常数或阈值应发布新版本，不得静默重释历史结果。本步骤结果尚只在测试/评测程序中运行，不写业务 `results` 表；因此本文不把算法单元测试当界面3或数据库落库验收。

## 6. 自动测试与实测结果

`software/tests/tst_processing.cpp/.h` 链接真实 `pulselab_processing`、模拟源和 Qt Test；`scripts\test.cmd` 已纳入 `tst_processing`（CTest 名 `pulse_processing`）。直接运行 Qt Test 含 `initTestCase/cleanupTestCase` 共 **12 passed, 0 failed, 0 skipped**，即 10 个具名业务测试方法（另有清理/初始化）：

| 测试方法 | 验证内容与期望 |
|---|---|
| `factoryHonorsFrozenConfigurationAndWindowSizes` | 配置校验/无效拒绝、正快照身份、按配置计算窗长、冻结上下文元数据 |
| `causalFiltersAndResultMetadataAreTraceable` | 固定前缀输入的移动平均/中值结果，原始值不变，样本序号/时间/窗口/快照/版本逐项可追溯；中值偶/奇窗口的边界序列 |
| `warmupRequiresAFullWindowBeforeAnyHeartRate` | 预热全过程 `Calculating/COLLECTING`、`Unknown`、无 BPM、窗口计数递增；第一个完整窗后 72±1、Good、≥0.9 一致性、10 峰 |
| `representativeScenariosAndFiltersRejectUnreliableSignals` | NormalFast 112±1.5、PoorContact 无效（过弱或噪声）、Noisy `Invalid/EXCESSIVE_NOISE` 且分≤29、NoSignal `Invalid/NO_SIGNAL`、Dropouts `Invalid/DATA_GAP`/窗口不完整；None、平均/中值(5/51)洁净有效与含噪无效 |
| `configuredHeartRateBoundsAreNeverBypassed` | 72 bpm 在配置 80–100 时判 RateOutOfBounds；快信号被配置 130–240 拒绝；无效时无 BPM |
| `sineBoundaryHeartRatesStayWithinTolerance` | 30/240 bpm 以及采样率 25/250 Hz 边界正弦：Valid、可接受、误差≤2 bpm、不绕过上下限 |
| `gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory` | `noteGap`、序号跳变、时间跳变、reset 清掉部分历史，不插值；恢复需完整连续窗；全过程无 BPM |
| `contactLossAndSaturationAreExplicitReasons` | 显式接触失败和饱和分别给出 `ContactLost`/`Saturation`，无 BPM，诊断有限且不可接受 |
| `sameContextAndRawWindowAreDeterministic` | 同上下文+同原始窗重复运行输出、BPM、质量、窗口完全一致 |
| `changingFrozenContextChangesMetadataAndOutput` | 更改采样率/滤波等冻结上下文会反映到元数据、窗长和输出，不复用旧配置解释新结果 |

### 6.1 固定合成样例

`docs/samples/signal-processing-reference.json` 由真实 C++ 工具 `pulselab_signal_reference --output docs/samples/signal-processing-reference.json`（`tools/signal_reference.cpp`）生成。默认配置：100 Hz、移动平均窗 5、心率窗 8000 ms（800 样本）、50–180 bpm、种子 20261225；每个场景请求 800 个源样本。结果 `algorithm_version` 为 `PulseLab.PPG.Reference/1.0.0`，可据此样本重跑。下表为实际输出摘录（数值四舍五入展示，完整原始样本/窗口在 JSON）：

| 场景 | 处理样本 | 心率状态/原因 | BPM | 质量/分数 | acRms | noiseRatio | 一致性 | 峰数 |
|---|---:|---|---:|---|---:|---:|---:|---:|
| `NORMAL_REST` | 800 | `VALID/NONE` | 72.000 | `GOOD` / 91.271 | 163.63 | 0.192 | 0.992 | 10 |
| `NORMAL_FAST` | 800 | `VALID/NONE` | 112.000 | `GOOD` / 89.167 | 153.11 | 0.233 | 0.984 | 15 |
| `POOR_CONTACT` | 800 | `INVALID/EXCESSIVE_NOISE` | 无 | `UNACCEPTABLE` / 29.000 | 57.52 | 2.043 | 1.000 | 3 |
| `NOISY` | 800 | `INVALID/EXCESSIVE_NOISE` | 无 | `UNACCEPTABLE` / 29.000 | 171.11 | 1.998 | 0.969 | 11 |
| `NO_SIGNAL` | 800 | `INVALID/NO_SIGNAL` | 无 | `UNACCEPTABLE` / 23.423 | 1.42 | 2.542 | 0.578 | 11 |
| `DROPOUTS` | 780 | `INVALID/DATA_GAP` | 无 | `UNKNOWN` / 0.000 | 0.00 | 0.000 | 0.000 | 0 |

`DROPOUTS` 在 800 个请求源样本中有样本位于缺段，因此报告仅处理连续源样本 780；最后的窗口不完整，按规则保持 `DATA_GAP`，不输出数字。`POOR_CONTACT`/`NO_SIGNAL` 仍可能检出若干候选峰或单项分数较高，但任一不可靠问题都会清零数字输出并封顶质量分；表展示了最终安全决策而非承诺所有场景都平凡通过。

## 7. 复现与步骤 07 接口边界

在 `software` 目录已配置/构建后，PowerShell 可运行 `scripts\test.cmd`（最终应看到含 `pulse_processing` 的 6/6 Passed），或直接运行 `build\windows\bin\Release\tst_processing.exe`（需使 Qt 6.8.3 的 `bin` 在 `PATH`）查看逐项输出。生成样例需先成功构建目标 `pulselab_signal_reference`、将 Qt bin 加入 `PATH`，再执行上面的参考命令；JSON 为 UTF-8，包含每场景最后结果、冻结配置、来源与输入样本。

步骤 07 应把真实 `DataBatch` 的样本按源序号/时间输入处理对象，监听缺口 `noteGap`，把原始与处理结果按来源窗口关联后写入既有结果表/实时模型；本步骤没有提前伪造这些流量或结果记录。真实设备校准、串口协议与临床验证仍属后续/范围外。
