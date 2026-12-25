#include "processing/signal_processor.h"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace pulselab::processing {
namespace {

constexpr double kNoSignalAcRms = 6.0;
constexpr double kWeakSignalAcRms = 24.0;
constexpr double kNoiseRatioBase = 0.55;
constexpr double kNoiseRatioRateCoefficient = 25.0;
constexpr double kMinimumNoiseRatioLimit = 0.65;
constexpr double kMinimumRhythmConsistency = 0.60;
constexpr double kMinimumAcceptableScore = 60.0;
constexpr double kFullAmplitudeAcRms = 120.0;
constexpr double kSaturationFraction = 0.02;

double median(std::vector<double> values)
{
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const std::size_t middle = values.size() / 2;
    return values[middle];
}

double clamp01(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

const char *issueKey(SignalIssue issue)
{
    switch (issue) {
    case SignalIssue::None: return "NONE";
    case SignalIssue::Collecting: return "COLLECTING";
    case SignalIssue::DataGap: return "DATA_GAP";
    case SignalIssue::ContactLost: return "CONTACT_LOST";
    case SignalIssue::Saturation: return "SATURATION";
    case SignalIssue::NoSignal: return "NO_SIGNAL";
    case SignalIssue::WeakSignal: return "WEAK_SIGNAL";
    case SignalIssue::ExcessiveNoise: return "EXCESSIVE_NOISE";
    case SignalIssue::FewBeats: return "FEW_BEATS";
    case SignalIssue::IrregularRhythm: return "IRREGULAR_RHYTHM";
    case SignalIssue::RateOutOfBounds: return "RATE_OUT_OF_BOUNDS";
    case SignalIssue::LowQuality: return "LOW_QUALITY";
    }
    return "UNKNOWN";
}

} // namespace

QString signalIssueKey(SignalIssue issue)
{
    return QString::fromLatin1(issueKey(issue));
}

QString signalIssueLabel(SignalIssue issue)
{
    switch (issue) {
    case SignalIssue::None: return QStringLiteral("无异常");
    case SignalIssue::Collecting: return QStringLiteral("采集预热中，等待完整分析窗");
    case SignalIssue::DataGap: return QStringLiteral("数据缺段，等待连续完整窗后重新评估");
    case SignalIssue::ContactLost: return QStringLiteral("接触状态异常");
    case SignalIssue::Saturation: return QStringLiteral("原始 ADC 饱和或削顶");
    case SignalIssue::NoSignal: return QStringLiteral("无有效脉搏信号");
    case SignalIssue::WeakSignal: return QStringLiteral("脉搏信号过弱，疑似接触不良");
    case SignalIssue::ExcessiveNoise: return QStringLiteral("高频噪声过大");
    case SignalIssue::FewBeats: return QStringLiteral("有效周期不足，无法估计心率");
    case SignalIssue::IrregularRhythm: return QStringLiteral("节律一致性不足");
    case SignalIssue::RateOutOfBounds: return QStringLiteral("估计心率超出已配置上下限");
    case SignalIssue::LowQuality: return QStringLiteral("综合信号质量不足");
    }
    return QStringLiteral("未知状态");
}

QString qualityLevelKey(QualityLevel level)
{
    switch (level) {
    case QualityLevel::Unknown: return QStringLiteral("UNKNOWN");
    case QualityLevel::Good: return QStringLiteral("GOOD");
    case QualityLevel::Fair: return QStringLiteral("FAIR");
    case QualityLevel::Poor: return QStringLiteral("POOR");
    case QualityLevel::Unacceptable: return QStringLiteral("UNACCEPTABLE");
    }
    return QStringLiteral("UNKNOWN");
}

QString qualityLevelLabel(QualityLevel level)
{
    switch (level) {
    case QualityLevel::Unknown: return QStringLiteral("待评估");
    case QualityLevel::Good: return QStringLiteral("良好");
    case QualityLevel::Fair: return QStringLiteral("可接受");
    case QualityLevel::Poor: return QStringLiteral("较差");
    case QualityLevel::Unacceptable: return QStringLiteral("不可接受");
    }
    return QStringLiteral("待评估");
}

QString heartRateStatusKey(HeartRateStatus status)
{
    switch (status) {
    case HeartRateStatus::Calculating: return QStringLiteral("CALCULATING");
    case HeartRateStatus::Valid: return QStringLiteral("VALID");
    case HeartRateStatus::Invalid: return QStringLiteral("INVALID");
    }
    return QStringLiteral("INVALID");
}

QString heartRateStatusLabel(HeartRateStatus status)
{
    switch (status) {
    case HeartRateStatus::Calculating: return QStringLiteral("计算中");
    case HeartRateStatus::Valid: return QStringLiteral("有效");
    case HeartRateStatus::Invalid: return QStringLiteral("无效");
    }
    return QStringLiteral("无效");
}

std::optional<SignalProcessor> SignalProcessor::create(const ProcessingContext &context,
                                                        QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return std::optional<SignalProcessor>();
    };
    const domain::ConfigValidation validation =
        domain::validateAcquisitionConfig(context.config);
    if (!validation.ok()) {
        return fail(validation.message);
    }
    if (context.configSnapshotId <= 0 || context.configVersionNo <= 0) {
        return fail(QStringLiteral("处理上下文缺少已保存的配置快照标识或版本号。"));
    }
    const int filterSamples = context.config.filterMethod == domain::FilterMethod::None
                                  ? 1
                                  : context.config.filterWindowSamples;
    const qint64 scaled = static_cast<qint64>(context.config.hrWindowMs)
                          * context.config.samplingRateHz;
    const int windowSamples = static_cast<int>((scaled + 500) / 1000);
    if (windowSamples < 2) {
        return fail(QStringLiteral("心率分析窗过短，无法形成处理窗口。"));
    }
    return SignalProcessor(context, filterSamples, windowSamples);
}

SignalProcessor::SignalProcessor(const ProcessingContext &context, int filterSamples,
                                 int windowSamples)
    : m_context(context)
    , m_filterSamples(filterSamples)
    , m_windowSamples(windowSamples)
{
}

RawWindowRef SignalProcessor::makeWindow(const std::deque<AdcSample> &samples)
{
    if (samples.empty()) {
        return {};
    }
    const AdcSample &first = samples.front();
    const AdcSample &last = samples.back();
    return {first.sourceSeq, last.sourceSeq, first.sampledAtUtcMs,
            last.sampledAtUtcMs, static_cast<int>(samples.size())};
}

RawWindowRef SignalProcessor::makeWindow(const std::deque<FilteredSample> &samples)
{
    if (samples.empty()) {
        return {};
    }
    const AdcSample &first = samples.front().input;
    const AdcSample &last = samples.back().input;
    return {first.sourceSeq, last.sourceSeq, first.sampledAtUtcMs,
            last.sampledAtUtcMs, static_cast<int>(samples.size())};
}

RawWindowRef SignalProcessor::currentFilterWindow() const
{
    return makeWindow(m_filterHistory);
}

RawWindowRef SignalProcessor::currentAnalysisWindow() const
{
    return makeWindow(m_analysisHistory);
}

void SignalProcessor::discardPartialHistory()
{
    m_filterHistory.clear();
    m_analysisHistory.clear();
}

void SignalProcessor::noteGap()
{
    discardPartialHistory();
    m_hasPrevious = false;
    m_recoveringGap = true;
}

void SignalProcessor::reset()
{
    discardPartialHistory();
    m_hasPrevious = false;
    m_recoveringGap = false;
    m_previous = {};
    m_nextResultIndex = 0;
}

double SignalProcessor::filter(const AdcSample &sample)
{
    m_filterHistory.push_back(sample);
    while (static_cast<int>(m_filterHistory.size()) > m_filterSamples) {
        m_filterHistory.pop_front();
    }
    if (m_context.config.filterMethod == domain::FilterMethod::None) {
        return static_cast<double>(sample.rawAdc);
    }
    if (m_context.config.filterMethod == domain::FilterMethod::MovingAverage) {
        double sum = 0.0;
        for (const AdcSample &entry : m_filterHistory) {
            sum += static_cast<double>(entry.rawAdc);
        }
        return sum / static_cast<double>(m_filterHistory.size());
    }
    std::vector<double> ordered;
    ordered.reserve(m_filterHistory.size());
    for (const AdcSample &entry : m_filterHistory) {
        ordered.push_back(static_cast<double>(entry.rawAdc));
    }
    std::sort(ordered.begin(), ordered.end());
    const std::size_t middle = ordered.size() / 2;
    if (ordered.size() % 2 == 1) {
        return ordered[middle];
    }
    return (ordered[middle - 1] + ordered[middle]) / 2.0;
}

ProcessingResult SignalProcessor::processSample(const AdcSample &sample)
{
    if (m_hasPrevious) {
        const double expectedMs = 1000.0 / m_context.config.samplingRateHz;
        const qint64 dt = sample.sampledAtUtcMs - m_previous.sampledAtUtcMs;
        const bool consecutiveSequence = sample.sourceSeq == m_previous.sourceSeq + 1;
        const bool expectedTime = std::abs(static_cast<double>(dt) - expectedMs) <= 1.01;
        if (!consecutiveSequence || !expectedTime) {
            noteGap();
        }
    }
    m_hasPrevious = true;
    m_previous = sample;
    return processContiguous(sample);
}

ProcessingResult SignalProcessor::processContiguous(const AdcSample &sample)
{
    ProcessingResult result;
    result.resultIndex = m_nextResultIndex++;
    result.sourceSeq = sample.sourceSeq;
    result.sampledAtUtcMs = sample.sampledAtUtcMs;
    result.rawAdc = sample.rawAdc;
    result.filteredAdc = filter(sample);
    result.algorithmVersion = QString::fromLatin1(kSignalAlgorithmVersion);
    result.configSnapshotId = m_context.configSnapshotId;
    result.configVersionNo = m_context.configVersionNo;
    result.config = m_context.config;

    m_analysisHistory.push_back({sample, result.filteredAdc});
    while (static_cast<int>(m_analysisHistory.size()) > m_windowSamples) {
        m_analysisHistory.pop_front();
    }

    result.filterWindow = makeWindow(m_filterHistory);
    result.analysisWindow = makeWindow(m_analysisHistory);

    if (static_cast<int>(m_analysisHistory.size()) < m_windowSamples) {
        const SignalIssue pending = m_recoveringGap ? SignalIssue::DataGap
                                                    : SignalIssue::Collecting;
        result.quality.level = QualityLevel::Unknown;
        result.quality.issues = {pending};
        result.quality.message = signalIssueLabel(pending);
        result.heartRate.status = m_recoveringGap ? HeartRateStatus::Invalid
                                                  : HeartRateStatus::Calculating;
        result.heartRate.issue = pending;
        result.heartRate.message = signalIssueLabel(pending);
        result.heartRate.intervalCount = 0;
        return result;
    }

    m_recoveringGap = false;
    result.heartRate = evaluate(&result.quality);
    return result;
}

HeartRateReading SignalProcessor::evaluate(SignalQuality *quality) const
{
    const int n = static_cast<int>(m_analysisHistory.size());
    const int samplingRate = m_context.config.samplingRateHz;
    std::vector<double> filtered(static_cast<std::size_t>(n));
    std::vector<double> prefix(static_cast<std::size_t>(n) + 1, 0.0);
    int saturated = 0;
    bool contactLost = false;
    for (int i = 0; i < n; ++i) {
        const FilteredSample &entry = m_analysisHistory[static_cast<std::size_t>(i)];
        filtered[static_cast<std::size_t>(i)] = entry.filtered;
        prefix[static_cast<std::size_t>(i) + 1] =
            prefix[static_cast<std::size_t>(i)] + entry.filtered;
        if (entry.input.rawAdc <= 0 || entry.input.rawAdc >= 4095) {
            ++saturated;
        }
        if (!entry.input.contactGood) {
            contactLost = true;
        }
    }

    // Slow baseline removal for the estimator only. This does not alter the
    // emitted filteredAdc: it removes <~0.5 Hz drift before peak measurement.
    const int radius = std::max(1, samplingRate);
    std::vector<double> ac(static_cast<std::size_t>(n), 0.0);
    double squareSum = 0.0;
    for (int i = 0; i < n; ++i) {
        const int left = std::max(0, i - radius);
        const int right = std::min(n - 1, i + radius);
        const double baseline = (prefix[static_cast<std::size_t>(right) + 1]
                                 - prefix[static_cast<std::size_t>(left)])
                                / static_cast<double>(right - left + 1);
        const double value = filtered[static_cast<std::size_t>(i)] - baseline;
        ac[static_cast<std::size_t>(i)] = value;
        squareSum += value * value;
    }
    const double acRms = std::sqrt(squareSum / static_cast<double>(n));

    // Measure raw sample-to-sample roughness before the selectable smoothing
    // stage. A very wide moving average can hide excessive acquisition noise;
    // quality must describe the source window rather than the chosen filter.
    // Detrend the raw series independently so the indicator is independent of
    // the configured filter method and window.
    std::vector<double> rawPrefix(static_cast<std::size_t>(n) + 1, 0.0);
    for (int i = 0; i < n; ++i) {
        rawPrefix[static_cast<std::size_t>(i) + 1] =
            rawPrefix[static_cast<std::size_t>(i)]
            + static_cast<double>(m_analysisHistory[static_cast<std::size_t>(i)].input.rawAdc);
    }
    std::vector<double> rawAc(static_cast<std::size_t>(n), 0.0);
    double rawSquareSum = 0.0;
    for (int i = 0; i < n; ++i) {
        const int left = std::max(0, i - radius);
        const int right = std::min(n - 1, i + radius);
        const double baseline = (rawPrefix[static_cast<std::size_t>(right) + 1]
                                 - rawPrefix[static_cast<std::size_t>(left)])
                                / static_cast<double>(right - left + 1);
        const double value =
            static_cast<double>(m_analysisHistory[static_cast<std::size_t>(i)].input.rawAdc)
            - baseline;
        rawAc[static_cast<std::size_t>(i)] = value;
        rawSquareSum += value * value;
    }
    const double rawAcRms = std::sqrt(rawSquareSum / static_cast<double>(n));
    double secondSquareSum = 0.0;
    for (int i = 1; i < n - 1; ++i) {
        const double second = rawAc[static_cast<std::size_t>(i) + 1]
                              - 2.0 * rawAc[static_cast<std::size_t>(i)]
                              + rawAc[static_cast<std::size_t>(i) - 1];
        secondSquareSum += second * second;
    }
    const double d2Rms = std::sqrt(secondSquareSum / static_cast<double>(std::max(1, n - 2)));
    const double noiseRatio = rawAcRms > 1e-9 ? d2Rms / rawAcRms : 0.0;

    double maxP = 0.0;
    for (double value : ac) {
        maxP = std::max(maxP, value);
    }
    const double threshold = 0.52 * maxP;
    std::vector<int> peaks;
    const int refractory = std::max(1, static_cast<int>(
        std::floor(60.0 * samplingRate / m_context.config.hrUpperBpm)));
    for (int i = 1; i < n - 1; ++i) {
        const double value = ac[static_cast<std::size_t>(i)];
        if (value <= threshold || value <= ac[static_cast<std::size_t>(i) - 1]
            || value < ac[static_cast<std::size_t>(i) + 1]) {
            continue;
        }
        if (!peaks.empty() && i - peaks.back() < refractory) {
            if (value > ac[static_cast<std::size_t>(peaks.back())]) {
                peaks.back() = i;
            }
            continue;
        }
        peaks.push_back(i);
    }

    std::vector<double> intervals;
    for (std::size_t i = 1; i < peaks.size(); ++i) {
        intervals.push_back(static_cast<double>(peaks[i] - peaks[i - 1]));
    }
    double consistency = 0.0;
    std::optional<double> estimatedBpm;
    if (!intervals.empty()) {
        double sum = 0.0;
        for (double value : intervals) {
            sum += value;
        }
        const double meanInterval = sum / static_cast<double>(intervals.size());
        std::vector<double> deviations;
        deviations.reserve(intervals.size());
        for (double value : intervals) {
            deviations.push_back(std::abs(value - meanInterval));
        }
        const double mad = median(deviations);
        consistency = meanInterval > 1e-9
                          ? clamp01(1.0 - 2.0 * mad / meanInterval)
                          : 0.0;
        estimatedBpm = 60.0 * samplingRate / meanInterval;
    }

    // At low sampling rates a clean pulse edge spans only a few samples and
    // therefore has a naturally larger second difference. Normalize the raw
    // roughness limit by rate while keeping a floor for high-rate acquisition.
    const double noiseRatioLimit = std::max(
        kMinimumNoiseRatioLimit,
        kNoiseRatioBase + kNoiseRatioRateCoefficient / static_cast<double>(samplingRate));
    const double amplitudeComponent = clamp01(acRms / kFullAmplitudeAcRms) * 25.0;
    const double noiseComponent = clamp01(1.0 - noiseRatio / noiseRatioLimit) * 35.0;
    const double rhythmComponent = consistency * 40.0;
    double score = amplitudeComponent + noiseComponent + rhythmComponent;

    QVector<SignalIssue> issues;
    auto addIssue = [&issues](SignalIssue issue) {
        if (!issues.contains(issue)) {
            issues.push_back(issue);
        }
    };
    if (contactLost) {
        addIssue(SignalIssue::ContactLost);
    }
    if (saturated > static_cast<int>(n * kSaturationFraction)) {
        addIssue(SignalIssue::Saturation);
    }
    if (acRms < kNoSignalAcRms) {
        addIssue(SignalIssue::NoSignal);
    } else if (acRms < kWeakSignalAcRms) {
        addIssue(SignalIssue::WeakSignal);
    }
    if (noiseRatio > noiseRatioLimit) {
        addIssue(SignalIssue::ExcessiveNoise);
    }
    if (intervals.empty()) {
        addIssue(SignalIssue::FewBeats);
    } else {
        if (consistency < kMinimumRhythmConsistency) {
            addIssue(SignalIssue::IrregularRhythm);
        }
        if (estimatedBpm && (*estimatedBpm < m_context.config.hrLowerBpm - 0.01
                             || *estimatedBpm > m_context.config.hrUpperBpm + 0.01)) {
            addIssue(SignalIssue::RateOutOfBounds);
        }
    }
    if (issues.isEmpty() && score < kMinimumAcceptableScore) {
        addIssue(SignalIssue::LowQuality);
    }

    if (quality) {
        quality->acRms = acRms;
        quality->noiseRatio = noiseRatio;
        quality->rhythmConsistency = consistency;
        quality->detectedBeats = static_cast<int>(peaks.size());
        quality->intervalCount = static_cast<int>(intervals.size());
        quality->issues = issues;
        if (!issues.isEmpty()) {
            score = std::min(score, 29.0);
            quality->level = QualityLevel::Unacceptable;
            QStringList labels;
            for (SignalIssue issue : issues) {
                labels.push_back(signalIssueLabel(issue));
            }
            quality->message = labels.join(QStringLiteral("；"));
        } else if (score >= 80.0) {
            quality->level = QualityLevel::Good;
            quality->message = QStringLiteral("信号质量良好");
        } else {
            quality->level = QualityLevel::Fair;
            quality->message = QStringLiteral("信号质量可接受");
        }
        quality->score = std::clamp(score, 0.0, 100.0);
    }

    HeartRateReading reading;
    reading.intervalCount = static_cast<int>(intervals.size());
    if (issues.isEmpty() && estimatedBpm) {
        reading.status = HeartRateStatus::Valid;
        reading.bpm = *estimatedBpm;
        reading.issue = SignalIssue::None;
        reading.message = QStringLiteral("有效心率");
    } else {
        reading.status = HeartRateStatus::Invalid;
        reading.issue = issues.isEmpty() ? SignalIssue::LowQuality : issues.front();
        reading.message = signalIssueLabel(reading.issue);
    }
    return reading;
}

} // namespace pulselab::processing
