#include "tst_processing.h"

#include "datasource/simulated_data_source.h"
#include "processing/signal_processor.h"

#include <QTest>

#include <algorithm>
#include <cmath>

using namespace pulselab::processing;
using namespace pulselab;

namespace {

constexpr qint64 kStartUtcMs = 1767225600000LL;
constexpr double kPi = 3.14159265358979323846;

domain::AcquisitionConfig defaultConfig()
{
    return domain::defaultAcquisitionConfig();
}

ProcessingContext contextFor(const domain::AcquisitionConfig &config,
                             qint64 snapshotId = 7, qint64 versionNo = 3)
{
    return {snapshotId, versionNo, config};
}

qint64 timestampFor(qint64 sequence, int samplingRateHz)
{
    return kStartUtcMs + (sequence * 1000LL) / samplingRateHz;
}

SignalProcessor makeProcessor(const ProcessingContext &context)
{
    QString error;
    auto processor = SignalProcessor::create(context, &error);
    if (!processor) {
        qFatal("Cannot create test processor: %s", qPrintable(error));
    }
    return std::move(*processor);
}

struct SimulationRun {
    QVector<ProcessingResult> results;
    QVector<qint64> raw;
    int gapSamples = 0;
};

SimulationRun runSimulator(const ProcessingContext &context,
                           datasource::SimulationScenario scenario, int count,
                           quint64 seed = 20261225ULL)
{
    SignalProcessor processor = makeProcessor(context);
    datasource::SimulationOptions options;
    options.samplingRateHz = context.config.samplingRateHz;
    options.seed = seed;
    options.scenario = scenario;
    datasource::SimulatedDataSource source(options);
    SimulationRun run;
    run.results.reserve(count);
    run.raw.reserve(count);
    for (int sequence = 0; sequence < count; ++sequence) {
        bool isGap = false;
        const qint64 raw = source.sampleValue(sequence, &isGap);
        if (isGap) {
            processor.noteGap();
            ++run.gapSamples;
            continue;
        }
        run.raw.push_back(raw);
        run.results.push_back(processor.processSample({
            sequence, timestampFor(sequence, options.samplingRateHz), raw, true
        }));
    }
    return run;
}

SimulationRun runSine(const ProcessingContext &context, double bpm, int count)
{
    SignalProcessor processor = makeProcessor(context);
    SimulationRun run;
    run.results.reserve(count);
    run.raw.reserve(count);
    for (int sequence = 0; sequence < count; ++sequence) {
        const double seconds = static_cast<double>(sequence) / context.config.samplingRateHz;
        const qint64 raw = std::clamp<qint64>(std::llround(
            2048.0 + 650.0 * std::sin(2.0 * kPi * bpm / 60.0 * seconds)), 0, 4095);
        run.raw.push_back(raw);
        run.results.push_back(processor.processSample({
            sequence, timestampFor(sequence, context.config.samplingRateHz), raw, true
        }));
    }
    return run;
}

bool hasIssue(const SignalQuality &quality, SignalIssue issue)
{
    return quality.issues.contains(issue);
}

} // namespace

void ProcessingTest::initTestCase()
{
    QCOMPARE(QString::fromLatin1(kSignalAlgorithmVersion),
             QStringLiteral("PulseLab.PPG.Reference/1.0.0"));
    QCOMPARE(signalIssueKey(SignalIssue::NoSignal), QStringLiteral("NO_SIGNAL"));
    QCOMPARE(qualityLevelKey(QualityLevel::Unacceptable), QStringLiteral("UNACCEPTABLE"));
    QCOMPARE(heartRateStatusKey(HeartRateStatus::Calculating), QStringLiteral("CALCULATING"));
}

void ProcessingTest::factoryHonorsFrozenConfigurationAndWindowSizes()
{
    QString error;
    const ProcessingContext defaults = contextFor(defaultConfig(), 41, 9);
    auto processor = SignalProcessor::create(defaults, &error);
    QVERIFY2(processor.has_value(), qPrintable(error));
    QCOMPARE(processor->windowSampleCount(), 800);
    QCOMPARE(processor->filterWindowSampleCount(), 5);
    QCOMPARE(processor->context().configSnapshotId, 41);
    QCOMPARE(processor->context().configVersionNo, 9);

    domain::AcquisitionConfig lowRate = defaultConfig();
    lowRate.samplingRateHz = 25;
    lowRate.hrWindowMs = 4000;
    lowRate.filterMethod = domain::FilterMethod::MovingMedian;
    lowRate.filterWindowSamples = 51;
    auto low = SignalProcessor::create(contextFor(lowRate), &error);
    QVERIFY2(low.has_value(), qPrintable(error));
    QCOMPARE(low->windowSampleCount(), 100);
    QCOMPARE(low->filterWindowSampleCount(), 51);

    domain::AcquisitionConfig unfiltered = defaultConfig();
    unfiltered.filterMethod = domain::FilterMethod::None;
    unfiltered.filterWindowSamples = 1;
    auto raw = SignalProcessor::create(contextFor(unfiltered), &error);
    QVERIFY2(raw.has_value(), qPrintable(error));
    QCOMPARE(raw->filterWindowSampleCount(), 1);

    domain::AcquisitionConfig invalid = defaultConfig();
    invalid.samplingRateHz = 24;
    error.clear();
    QVERIFY(!SignalProcessor::create(contextFor(invalid), &error).has_value());
    QVERIFY(!error.isEmpty());

    invalid = defaultConfig();
    invalid.filterMethod = domain::FilterMethod::MovingAverage;
    invalid.filterWindowSamples = 4;
    QVERIFY(!SignalProcessor::create(contextFor(invalid), &error).has_value());

    invalid = defaultConfig();
    invalid.hrLowerBpm = 100;
    invalid.hrUpperBpm = 110;
    QVERIFY(!SignalProcessor::create(contextFor(invalid), &error).has_value());

    QVERIFY(!SignalProcessor::create({0, 1, defaultConfig()}, &error).has_value());
    QVERIFY(!SignalProcessor::create({1, 0, defaultConfig()}, &error).has_value());
}

void ProcessingTest::causalFiltersAndResultMetadataAreTraceable()
{
    const QVector<qint64> raw{100, 200, 50, 80, 120};

    domain::AcquisitionConfig average = defaultConfig();
    average.filterWindowSamples = 3;
    SignalProcessor avg = makeProcessor(contextFor(average));
    const QVector<double> expectedAverage{100.0, 150.0, 350.0 / 3.0, 110.0, 250.0 / 3.0};
    for (int i = 0; i < raw.size(); ++i) {
        const ProcessingResult result = avg.processSample(
            {i, timestampFor(i, 100), raw.at(i), true});
        QVERIFY(std::abs(result.filteredAdc - expectedAverage.at(i)) < 1e-9);
        QVERIFY(result.filteredAdc >= 0.0);
        QCOMPARE(result.algorithmVersion, QString::fromLatin1(kSignalAlgorithmVersion));
        QCOMPARE(result.configSnapshotId, qint64(7));
        QCOMPARE(result.configVersionNo, qint64(3));
        QCOMPARE(result.rawAdc, raw.at(i));
        QCOMPARE(result.sourceSeq, qint64(i));
        QCOMPARE(result.sampledAtUtcMs, timestampFor(i, 100));
    }

    domain::AcquisitionConfig median = defaultConfig();
    median.filterMethod = domain::FilterMethod::MovingMedian;
    median.filterWindowSamples = 3;
    SignalProcessor med = makeProcessor(contextFor(median));
    const QVector<double> expectedMedian{100.0, 150.0, 100.0, 80.0, 80.0};
    for (int i = 0; i < raw.size(); ++i) {
        const ProcessingResult result = med.processSample(
            {i, timestampFor(i, 100), raw.at(i), true});
        QVERIFY(std::abs(result.filteredAdc - expectedMedian.at(i)) < 1e-9);
    }

    domain::AcquisitionConfig none = defaultConfig();
    none.filterMethod = domain::FilterMethod::None;
    none.filterWindowSamples = 1;
    SignalProcessor passthrough = makeProcessor(contextFor(none));
    for (int i = 0; i < raw.size(); ++i) {
        const ProcessingResult result = passthrough.processSample(
            {i, timestampFor(i, 100), raw.at(i), true});
        QCOMPARE(result.filteredAdc, static_cast<double>(raw.at(i)));
        QCOMPARE(result.filterWindow.sampleCount, 1);
    }

    const ProcessingContext frozen = contextFor(defaultConfig(), 51, 12);
    const SimulationRun run = runSimulator(frozen, datasource::SimulationScenario::NormalRest, 1000);
    QCOMPARE(run.results.size(), 1000);
    QCOMPARE(run.gapSamples, 0);
    const ProcessingResult &last = run.results.constLast();
    QCOMPARE(last.resultIndex, quint64(999));
    QCOMPARE(last.sourceSeq, qint64(999));
    QCOMPARE(last.rawAdc, run.raw.constLast());
    QCOMPARE(last.sampledAtUtcMs, timestampFor(999, 100));
    QCOMPARE(last.filterWindow.sampleCount, 5);
    QCOMPARE(last.filterWindow.firstSourceSeq, qint64(995));
    QCOMPARE(last.filterWindow.lastSourceSeq, qint64(999));
    QCOMPARE(last.analysisWindow.sampleCount, 800);
    QCOMPARE(last.analysisWindow.firstSourceSeq, qint64(200));
    QCOMPARE(last.analysisWindow.lastSourceSeq, qint64(999));
    QCOMPARE(last.analysisWindow.firstSampledAtUtcMs, timestampFor(200, 100));
    QCOMPARE(last.analysisWindow.lastSampledAtUtcMs, timestampFor(999, 100));
    QCOMPARE(last.algorithmVersion, QString::fromLatin1(kSignalAlgorithmVersion));
    QCOMPARE(last.configSnapshotId, qint64(51));
    QCOMPARE(last.configVersionNo, qint64(12));
    QCOMPARE(last.config.hrWindowMs, 8000);
    QVERIFY(last.heartRate.status == HeartRateStatus::Valid);
    QVERIFY(last.quality.score >= 0.0 && last.quality.score <= 100.0);
    QVERIFY(std::isfinite(last.quality.acRms));
    QVERIFY(std::isfinite(last.quality.noiseRatio));
    QVERIFY(std::isfinite(last.quality.rhythmConsistency));
}

void ProcessingTest::warmupRequiresAFullWindowBeforeAnyHeartRate()
{
    const ProcessingContext context = contextFor(defaultConfig());
    const SimulationRun run = runSimulator(context, datasource::SimulationScenario::NormalRest, 800);
    QCOMPARE(run.results.size(), 800);
    for (int i = 0; i < 799; ++i) {
        const ProcessingResult &result = run.results.at(i);
        QVERIFY(result.heartRate.status == HeartRateStatus::Calculating);
        QVERIFY(!result.heartRate.bpm.has_value());
        QVERIFY(result.heartRate.issue == SignalIssue::Collecting);
        QVERIFY(result.quality.level == QualityLevel::Unknown);
        QVERIFY(result.quality.issues.contains(SignalIssue::Collecting));
        QVERIFY(!result.quality.acceptable());
        QCOMPARE(result.quality.intervalCount, 0);
        QCOMPARE(result.heartRate.intervalCount, 0);
        QCOMPARE(result.analysisWindow.sampleCount, i + 1);
        QCOMPARE(result.analysisWindow.firstSourceSeq, qint64(0));
        QCOMPARE(result.analysisWindow.lastSourceSeq, qint64(i));
    }
    const ProcessingResult &last = run.results.constLast();
    QVERIFY(last.heartRate.status == HeartRateStatus::Valid);
    QVERIFY(last.heartRate.bpm.has_value());
    QVERIFY(std::abs(*last.heartRate.bpm - 72.0) <= 1.0);
    QVERIFY(last.heartRate.issue == SignalIssue::None);
    QVERIFY(last.quality.level == QualityLevel::Good);
    QVERIFY(last.quality.acceptable());
    QVERIFY(last.quality.issues.isEmpty());
    QVERIFY(last.quality.score >= 80.0);
    QVERIFY(last.quality.rhythmConsistency >= 0.9);
    QCOMPARE(last.quality.detectedBeats, 10);
    QVERIFY(last.heartRate.intervalCount >= 1);
    QCOMPARE(last.analysisWindow.sampleCount, 800);
}

void ProcessingTest::representativeScenariosAndFiltersRejectUnreliableSignals()
{
    using datasource::SimulationScenario;
    const ProcessingContext defaults = contextFor(defaultConfig());

    const SimulationRun fast = runSimulator(defaults, SimulationScenario::NormalFast, 800);
    QVERIFY(fast.results.constLast().heartRate.status == HeartRateStatus::Valid);
    QVERIFY(std::abs(*fast.results.constLast().heartRate.bpm - 112.0) <= 1.5);
    QVERIFY(fast.results.constLast().quality.acceptable());

    const SimulationRun poor = runSimulator(defaults, SimulationScenario::PoorContact, 800);
    const ProcessingResult &lowPerfusion = poor.results.constLast();
    QVERIFY(lowPerfusion.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(!lowPerfusion.heartRate.bpm.has_value());
    QVERIFY(hasIssue(lowPerfusion.quality, SignalIssue::ExcessiveNoise)
            || hasIssue(lowPerfusion.quality, SignalIssue::WeakSignal));
    QVERIFY(!lowPerfusion.quality.acceptable());

    const SimulationRun noisy = runSimulator(defaults, SimulationScenario::Noisy, 800);
    const ProcessingResult &noise = noisy.results.constLast();
    QVERIFY(noise.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(!noise.heartRate.bpm.has_value());
    QVERIFY(noise.heartRate.issue == SignalIssue::ExcessiveNoise);
    QVERIFY(hasIssue(noise.quality, SignalIssue::ExcessiveNoise));
    QVERIFY(noise.quality.level == QualityLevel::Unacceptable);
    QVERIFY(!noise.quality.acceptable());
    QVERIFY(noise.quality.score <= 29.0);

    const SimulationRun noSignal = runSimulator(defaults, SimulationScenario::NoSignal, 800);
    const ProcessingResult &flat = noSignal.results.constLast();
    QVERIFY(flat.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(!flat.heartRate.bpm.has_value());
    QVERIFY(flat.heartRate.issue == SignalIssue::NoSignal);
    QVERIFY(hasIssue(flat.quality, SignalIssue::NoSignal));
    QVERIFY(!flat.quality.acceptable());
    QVERIFY(flat.quality.acRms < 6.0);

    const SimulationRun dropouts = runSimulator(defaults, SimulationScenario::Dropouts, 800);
    QVERIFY(dropouts.gapSamples > 0);
    const ProcessingResult &interrupted = dropouts.results.constLast();
    QVERIFY(interrupted.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(!interrupted.heartRate.bpm.has_value());
    QVERIFY(interrupted.heartRate.issue == SignalIssue::DataGap);
    QVERIFY(hasIssue(interrupted.quality, SignalIssue::DataGap));
    QVERIFY(interrupted.quality.level == QualityLevel::Unknown);
    QVERIFY(interrupted.analysisWindow.sampleCount < 800);
    QVERIFY(!interrupted.quality.acceptable());

    for (domain::FilterMethod method : {domain::FilterMethod::None,
                                        domain::FilterMethod::MovingAverage,
                                        domain::FilterMethod::MovingMedian}) {
        for (int window : {5, 51}) {
            if (method == domain::FilterMethod::None && window != 5) {
                continue;
            }
            domain::AcquisitionConfig config = defaultConfig();
            config.filterMethod = method;
            config.filterWindowSamples =
                method == domain::FilterMethod::None ? 1 : window;
            const ProcessingContext context = contextFor(config);
            const SimulationRun clean =
                runSimulator(context, SimulationScenario::NormalRest, 1500);
            QVERIFY2(clean.results.constLast().heartRate.status == HeartRateStatus::Valid,
                     qPrintable(domain::filterMethodKey(method)
                                + QStringLiteral(" window=%1").arg(window)));
            const double cleanBpm = clean.results.constLast().heartRate.bpm.value_or(-1.0);
            QVERIFY2(std::abs(cleanBpm - 72.0) <= 1.5,
                     qPrintable(domain::filterMethodKey(method)
                                + QStringLiteral(" window=%1 bpm=%2").arg(window).arg(cleanBpm)));

            const SimulationRun bad =
                runSimulator(context, SimulationScenario::Noisy, 1500);
            const ProcessingResult &result = bad.results.constLast();
            QVERIFY2(result.heartRate.status == HeartRateStatus::Invalid,
                     qPrintable(domain::filterMethodKey(method)
                                + QStringLiteral(" window=%1").arg(window)));
            QVERIFY(!result.heartRate.bpm.has_value());
            QVERIFY(hasIssue(result.quality, SignalIssue::ExcessiveNoise));
            QVERIFY(!result.quality.acceptable());
        }
    }
}

void ProcessingTest::configuredHeartRateBoundsAreNeverBypassed()
{
    domain::AcquisitionConfig narrow = defaultConfig();
    narrow.hrLowerBpm = 80;
    narrow.hrUpperBpm = 100;
    narrow.hrWindowMs = 4000;
    QVERIFY(domain::validateAcquisitionConfig(narrow).ok());
    const SimulationRun belowRange = runSimulator(contextFor(narrow),
                                                   datasource::SimulationScenario::NormalRest,
                                                   1000);
    const ProcessingResult &result = belowRange.results.constLast();
    QVERIFY(result.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(!result.heartRate.bpm.has_value());
    QVERIFY(result.heartRate.issue == SignalIssue::RateOutOfBounds
            || hasIssue(result.quality, SignalIssue::RateOutOfBounds));
    QVERIFY(hasIssue(result.quality, SignalIssue::RateOutOfBounds));
    QVERIFY(!result.quality.acceptable());

    domain::AcquisitionConfig high = defaultConfig();
    high.hrLowerBpm = 130;
    high.hrUpperBpm = 240;
    const SimulationRun fastBelowRange = runSimulator(contextFor(high),
                                                       datasource::SimulationScenario::NormalFast,
                                                       800);
    QVERIFY(!fastBelowRange.results.constLast().heartRate.bpm.has_value());
    QVERIFY(hasIssue(fastBelowRange.results.constLast().quality,
                     SignalIssue::RateOutOfBounds));
}

void ProcessingTest::sineBoundaryHeartRatesStayWithinTolerance()
{
    domain::AcquisitionConfig bounds = defaultConfig();
    bounds.hrWindowMs = 4000;
    bounds.hrLowerBpm = 30;
    bounds.hrUpperBpm = 240;
    QVERIFY(domain::validateAcquisitionConfig(bounds).ok());

    for (domain::FilterMethod method : {domain::FilterMethod::MovingAverage,
                                        domain::FilterMethod::MovingMedian}) {
        bounds.filterMethod = method;
        bounds.filterWindowSamples = 5;
        const SimulationRun low = runSine(contextFor(bounds), 30.0, 1000);
        QVERIFY(low.results.constLast().heartRate.status == HeartRateStatus::Valid);
        QVERIFY(low.results.constLast().heartRate.bpm.has_value());
        QVERIFY(std::abs(*low.results.constLast().heartRate.bpm - 30.0) <= 2.0);
        QVERIFY(*low.results.constLast().heartRate.bpm >= 30.0);
        QVERIFY(low.results.constLast().quality.acceptable());

        const SimulationRun high = runSine(contextFor(bounds), 240.0, 1000);
        QVERIFY(high.results.constLast().heartRate.status == HeartRateStatus::Valid);
        QVERIFY(high.results.constLast().heartRate.bpm.has_value());
        QVERIFY(std::abs(*high.results.constLast().heartRate.bpm - 240.0) <= 2.0);
        QVERIFY(*high.results.constLast().heartRate.bpm <= 240.0);
        QVERIFY(high.results.constLast().quality.acceptable());
    }

    domain::AcquisitionConfig lowRate = bounds;
    lowRate.samplingRateHz = 25;
    lowRate.hrWindowMs = 8000;
    lowRate.filterMethod = domain::FilterMethod::MovingAverage;
    QVERIFY(domain::validateAcquisitionConfig(lowRate).ok());
    const SimulationRun low25 = runSine(contextFor(lowRate), 30.0, 1000);
    QVERIFY(low25.results.constLast().heartRate.status == HeartRateStatus::Valid);
    QVERIFY(std::abs(*low25.results.constLast().heartRate.bpm - 30.0) <= 2.0);

    domain::AcquisitionConfig highRate = bounds;
    highRate.samplingRateHz = 250;
    highRate.hrWindowMs = 4000;
    highRate.filterMethod = domain::FilterMethod::MovingAverage;
    QVERIFY(domain::validateAcquisitionConfig(highRate).ok());
    const SimulationRun high250 = runSine(contextFor(highRate), 240.0, 1000);
    QVERIFY(high250.results.constLast().heartRate.status == HeartRateStatus::Valid);
    QVERIFY(std::abs(*high250.results.constLast().heartRate.bpm - 240.0) <= 2.0);
}

void ProcessingTest::gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory()
{
    const ProcessingContext context = contextFor(defaultConfig(), 71, 5);
    datasource::SimulationOptions options;
    options.samplingRateHz = 100;
    options.seed = 20261225ULL;
    options.scenario = datasource::SimulationScenario::NormalRest;
    datasource::SimulatedDataSource source(options);

    SignalProcessor processor = makeProcessor(context);
    ProcessingResult last;
    for (int sequence = 0; sequence < 800; ++sequence) {
        bool isGap = false;
        const qint64 raw = source.sampleValue(sequence, &isGap);
        QVERIFY(!isGap);
        last = processor.processSample({sequence, timestampFor(sequence, 100), raw, true});
    }
    QVERIFY(last.heartRate.status == HeartRateStatus::Valid);

    processor.noteGap();
    bool isGap = false;
    const qint64 firstAfterGap = source.sampleValue(800, &isGap);
    QVERIFY(!isGap);
    last = processor.processSample({800, timestampFor(800, 100), firstAfterGap, true});
    QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(last.heartRate.issue == SignalIssue::DataGap);
    QVERIFY(!last.heartRate.bpm.has_value());
    QVERIFY(last.quality.issues.contains(SignalIssue::DataGap));
    QCOMPARE(last.analysisWindow.sampleCount, 1);
    QCOMPARE(last.analysisWindow.firstSourceSeq, qint64(800));
    for (int sequence = 801; sequence < 1599; ++sequence) {
        const qint64 raw = source.sampleValue(sequence, &isGap);
        QVERIFY(!isGap);
        last = processor.processSample({sequence, timestampFor(sequence, 100), raw, true});
        QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
        QVERIFY(last.heartRate.issue == SignalIssue::DataGap);
        QCOMPARE(last.analysisWindow.sampleCount, sequence - 800 + 1);
    }
    const qint64 recoveryLastRaw = source.sampleValue(1599, &isGap);
    QVERIFY(!isGap);
    last = processor.processSample({1599, timestampFor(1599, 100), recoveryLastRaw, true});
    QVERIFY(last.heartRate.status == HeartRateStatus::Valid);
    QVERIFY(last.heartRate.bpm.has_value());
    QCOMPARE(last.analysisWindow.sampleCount, 800);
    QCOMPARE(last.analysisWindow.firstSourceSeq, qint64(800));
    QCOMPARE(last.analysisWindow.lastSourceSeq, qint64(1599));

    processor.reset();
    const qint64 restartedRaw = source.sampleValue(0, &isGap);
    QVERIFY(!isGap);
    last = processor.processSample({0, timestampFor(0, 100), restartedRaw, true});
    QCOMPARE(last.resultIndex, quint64(0));
    QVERIFY(last.heartRate.status == HeartRateStatus::Calculating);
    QVERIFY(last.heartRate.issue == SignalIssue::Collecting);
    QVERIFY(!last.heartRate.bpm.has_value());
    QCOMPARE(last.analysisWindow.sampleCount, 1);
    QCOMPARE(last.configSnapshotId, qint64(71));
    QCOMPARE(last.configVersionNo, qint64(5));

    SignalProcessor sequenceJump = makeProcessor(context);
    for (int sequence = 0; sequence < 400; ++sequence) {
        const qint64 raw = source.sampleValue(sequence, &isGap);
        sequenceJump.processSample({sequence, timestampFor(sequence, 100), raw, true});
    }
    const qint64 afterJump = source.sampleValue(600, &isGap);
    last = sequenceJump.processSample({600, timestampFor(600, 100), afterJump, true});
    QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(last.heartRate.issue == SignalIssue::DataGap);
    QCOMPARE(last.analysisWindow.sampleCount, 1);
    QCOMPARE(last.analysisWindow.firstSourceSeq, qint64(600));

    SignalProcessor badTimestamp = makeProcessor(context);
    for (int sequence = 0; sequence < 400; ++sequence) {
        const qint64 raw = source.sampleValue(sequence, &isGap);
        badTimestamp.processSample({sequence, timestampFor(sequence, 100), raw, true});
    }
    const qint64 lateRaw = source.sampleValue(400, &isGap);
    last = badTimestamp.processSample({400, timestampFor(400, 100) + 5, lateRaw, true});
    QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(last.heartRate.issue == SignalIssue::DataGap);
    QCOMPARE(last.analysisWindow.sampleCount, 1);
    QVERIFY(!last.heartRate.bpm.has_value());

    const SimulationRun ordinary = runSimulator(context, datasource::SimulationScenario::NormalRest, 900);
    QCOMPARE(ordinary.results.at(899).analysisWindow.firstSourceSeq, qint64(100));
    QCOMPARE(ordinary.results.at(899).analysisWindow.lastSourceSeq, qint64(899));
    QVERIFY(ordinary.results.at(899).heartRate.status == HeartRateStatus::Valid);
}

void ProcessingTest::contactLossAndSaturationAreExplicitReasons()
{
    const ProcessingContext context = contextFor(defaultConfig());
    datasource::SimulationOptions options;
    options.samplingRateHz = 100;
    options.seed = 20261225ULL;
    options.scenario = datasource::SimulationScenario::NormalRest;
    datasource::SimulatedDataSource source(options);
    SignalProcessor contact = makeProcessor(context);
    ProcessingResult last;
    for (int sequence = 0; sequence < 800; ++sequence) {
        bool isGap = false;
        const qint64 raw = source.sampleValue(sequence, &isGap);
        last = contact.processSample({
            sequence, timestampFor(sequence, 100), raw, sequence != 799
        });
    }
    QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(last.heartRate.issue == SignalIssue::ContactLost);
    QVERIFY(last.quality.issues.contains(SignalIssue::ContactLost));
    QVERIFY(!last.heartRate.bpm.has_value());
    QVERIFY(!last.quality.acceptable());

    SignalProcessor saturated = makeProcessor(context);
    for (int sequence = 0; sequence < 800; ++sequence) {
        last = saturated.processSample(
            {sequence, timestampFor(sequence, 100), 4095, true});
    }
    QVERIFY(last.heartRate.status == HeartRateStatus::Invalid);
    QVERIFY(last.heartRate.issue == SignalIssue::Saturation);
    QVERIFY(last.quality.issues.contains(SignalIssue::Saturation));
    QVERIFY(!last.heartRate.bpm.has_value());
    QVERIFY(std::isfinite(last.quality.noiseRatio));
    QVERIFY(!last.quality.acceptable());
}

void ProcessingTest::sameContextAndRawWindowAreDeterministic()
{
    const ProcessingContext context = contextFor(defaultConfig(), 44, 6);
    const SimulationRun first = runSimulator(context, datasource::SimulationScenario::NormalRest, 1000);
    const SimulationRun second = runSimulator(context, datasource::SimulationScenario::NormalRest, 1000);
    QCOMPARE(first.results.size(), second.results.size());
    QCOMPARE(first.raw, second.raw);
    for (int i = 0; i < first.results.size(); ++i) {
        const ProcessingResult &a = first.results.at(i);
        const ProcessingResult &b = second.results.at(i);
        QCOMPARE(a.resultIndex, b.resultIndex);
        QCOMPARE(a.sourceSeq, b.sourceSeq);
        QCOMPARE(a.rawAdc, b.rawAdc);
        QCOMPARE(a.filteredAdc, b.filteredAdc);
        QCOMPARE(a.quality.score, b.quality.score);
        QCOMPARE(a.quality.noiseRatio, b.quality.noiseRatio);
        QCOMPARE(a.quality.acRms, b.quality.acRms);
        QCOMPARE(a.quality.rhythmConsistency, b.quality.rhythmConsistency);
        QCOMPARE(a.quality.level, b.quality.level);
        QCOMPARE(a.quality.issues, b.quality.issues);
        QCOMPARE(a.heartRate.status, b.heartRate.status);
        QCOMPARE(a.heartRate.bpm.has_value(), b.heartRate.bpm.has_value());
        if (a.heartRate.bpm) {
            QCOMPARE(*a.heartRate.bpm, *b.heartRate.bpm);
        }
        QCOMPARE(a.analysisWindow.firstSourceSeq, b.analysisWindow.firstSourceSeq);
        QCOMPARE(a.analysisWindow.lastSourceSeq, b.analysisWindow.lastSourceSeq);
        QCOMPARE(a.configSnapshotId, qint64(44));
        QCOMPARE(a.configVersionNo, qint64(6));
    }
}

void ProcessingTest::changingFrozenContextChangesMetadataAndOutput()
{
    const ProcessingContext original = contextFor(defaultConfig(), 81, 1);
    const SimulationRun baseline = runSimulator(original, datasource::SimulationScenario::NormalRest, 1000);
    QVERIFY(baseline.results.constLast().heartRate.status == HeartRateStatus::Valid);

    ProcessingContext medianContext = original;
    medianContext.configSnapshotId = 82;
    medianContext.configVersionNo = 2;
    medianContext.config.filterMethod = domain::FilterMethod::MovingMedian;
    const SimulationRun median = runSimulator(medianContext, datasource::SimulationScenario::NormalRest, 1000);
    QVERIFY(median.results.constLast().heartRate.status == HeartRateStatus::Valid);
    QVERIFY(std::abs(*median.results.constLast().heartRate.bpm - 72.0) <= 1.5);
    QCOMPARE(median.results.constLast().configSnapshotId, qint64(82));
    QCOMPARE(median.results.constLast().configVersionNo, qint64(2));
    QVERIFY(median.results.constLast().config.filterMethod == domain::FilterMethod::MovingMedian);
    QCOMPARE(baseline.results.constLast().configVersionNo, qint64(1));
    bool filterDiffers = false;
    for (int i = 0; i < baseline.results.size(); ++i) {
        if (std::abs(baseline.results.at(i).filteredAdc - median.results.at(i).filteredAdc) > 0.01) {
            filterDiffers = true;
            break;
        }
    }
    QVERIFY(filterDiffers);

    ProcessingContext shorterWindow = original;
    shorterWindow.configSnapshotId = 83;
    shorterWindow.configVersionNo = 3;
    shorterWindow.config.hrWindowMs = 4000;
    SignalProcessor shortProcessor = makeProcessor(shorterWindow);
    QCOMPARE(shortProcessor.windowSampleCount(), 400);
    const SimulationRun shortRun = runSimulator(shorterWindow, datasource::SimulationScenario::NormalRest, 1200);
    const ProcessingResult &last = shortRun.results.constLast();
    QCOMPARE(last.analysisWindow.sampleCount, 400);
    QCOMPARE(last.analysisWindow.firstSourceSeq, qint64(800));
    QCOMPARE(last.analysisWindow.lastSourceSeq, qint64(1199));
    QVERIFY(last.heartRate.status == HeartRateStatus::Valid);
    QVERIFY(std::abs(*last.heartRate.bpm - 72.0) <= 1.5);
    QCOMPARE(last.config.hrWindowMs, 4000);
    QCOMPARE(last.configSnapshotId, qint64(83));
    QCOMPARE(last.configVersionNo, qint64(3));
    QCOMPARE(original.config.hrWindowMs, 8000);
}

void ProcessingTest::liveWindowSurvivesBriefDisturbancesAfterWarmup()
{
    for(int hz:{50,100}){
        auto cfg=defaultConfig();
        cfg.samplingRateHz=hz;
        cfg.hrWindowMs=6000;
        cfg.hrLowerBpm=60;
        cfg.hrUpperBpm=150;
        auto ctx=contextFor(cfg);
        ctx.liveChecks=true;
        auto processor=makeProcessor(ctx);
        qint64 seq=0;
        auto feed=[&](int raw){
            AdcSample a{seq,timestampFor(seq,hz),raw,true};
            ++seq;
            return processor.processSample(a);
        };
        auto wave=[&](int i,int bpm){
            return feed(qRound(1900+270*std::sin(2*kPi*i*bpm/(60.*hz))));
        };
        for(int i=0;i<6*hz-1;++i)QVERIFY(!wave(i,75).heartRate.bpm);
        QVERIFY(wave(6*hz-1,75).heartRate.bpm);
        // 成功预热后，短暂异常不丢失进度，异常期间不输出有效读数。
        for(int raw:{4095,0,3500}){
            const auto bad=feed(raw);
            QVERIFY(!bad.resetWindow && !bad.heartRate.bpm && bad.transientMs>0);
            QCOMPARE(processor.currentAnalysisWindow().sampleCount,6*hz);
            for(int i=0;i<hz;++i){
                const auto ok=wave(int(seq),75);
                QVERIFY(!ok.resetWindow);
                if(i==hz-1)QVERIFY(ok.heartRate.bpm);
            }
        }
        for(int i=1;i<2*hz;++i){
            const auto r=feed(i%2?0:4095);
            QVERIFY(!r.resetWindow && r.transientMs>0 && !r.heartRate.bpm);
        }
        QVERIFY(feed(0).resetWindow);
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        QVERIFY(feed(3500).transientMs==0);
        QVERIFY(feed(0).resetWindow);
        for(int bpm:{45,180}){
            processor.reset();
            QString reason;
            for(int i=0;i<5*hz;++i){
                auto r=wave(i,bpm);
                QVERIFY(!r.heartRate.bpm);
                if(r.resetWindow){reason=r.heartRate.message;break;}
            }
            QVERIFY2(!reason.isEmpty(),"脉率超界应在六秒前清空");
            if(bpm==180)QCOMPARE(reason,QString("脉率过高"));
            else QVERIFY(reason.contains("过低"));
        }
        processor.reset();
        for(int i=0;i<hz;++i)feed(2000);
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        processor.reset();
        for(int i=0;i<hz;++i)feed(qRound(1900+25*std::sin(2*kPi*i/hz)));
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        processor.reset();
        for(int i=0;i<hz;++i)feed(2000+(i%2?100:-100));
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        processor.reset();
        for(int i=0;i<6*hz;++i)wave(i,75);
        QVERIFY(processor.currentAnalysisWindow().sampleCount==6*hz);
        for(int i=0;i<hz;++i)QVERIFY(!feed(1900).resetWindow);
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,6*hz);
        for(int i=0;i<3*hz;++i)feed(1900);
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        processor.reset();
        for(int i=0;i<60*hz;++i){
            const auto r=(i>=7*hz && i%(3*hz)<hz/10)?feed(4095):wave(i,75);
            QVERIFY2(!r.resetWindow,qPrintable(QString("%1 Hz 第 %2 点 %3").arg(hz).arg(i).arg(r.quality.message)));
            if(i>=6*hz)QCOMPARE(r.analysisWindow.sampleCount,6*hz);
        }
        QVERIFY(!feed(4095).resetWindow);
        ++seq;
        QVERIFY(wave(int(seq),75).resetWindow);
        QCOMPARE(processor.currentAnalysisWindow().sampleCount,0);
        processor.noteGap();
        QCOMPARE(wave(0,75).analysisWindow.sampleCount,1);
    }
}

QTEST_APPLESS_MAIN(ProcessingTest)
