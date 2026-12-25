#include "datasource/simulated_data_source.h"
#include "processing/signal_processor.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <cmath>
#include <utility>

using namespace pulselab::processing;

namespace {

constexpr qint64 kSampleStartUtcMs = 1767225600000LL;

struct ScenarioSpec {
    pulselab::datasource::SimulationScenario scenario;
    double nominalBpm;
    const char *expectedDisposition;
};

struct VariantSpec {
    QString name;
    int samplingRateHz = 100;
    pulselab::domain::FilterMethod filterMethod = pulselab::domain::FilterMethod::MovingAverage;
    int filterWindowSamples = 5;
    int hrWindowMs = 8000;
    int lowerBpm = 50;
    int upperBpm = 180;
    bool useSimulator = true;
    pulselab::datasource::SimulationScenario scenario =
        pulselab::datasource::SimulationScenario::NormalRest;
    double sineBpm = 72.0;
    int sourceSamples = 0;
};

ProcessingResult runVariant(const VariantSpec &spec)
{
    const ProcessingContext context{1, 1, {
        spec.samplingRateHz, spec.filterMethod, spec.filterWindowSamples,
        spec.hrWindowMs, spec.lowerBpm, spec.upperBpm
    }};
    auto processor = SignalProcessor::create(context);
    Q_ASSERT(processor);
    pulselab::datasource::SimulationOptions options;
    options.samplingRateHz = spec.samplingRateHz;
    options.seed = 20261225ULL;
    options.scenario = spec.scenario;
    pulselab::datasource::SimulatedDataSource simulator(options);
    const int count = spec.sourceSamples > 0
                          ? spec.sourceSamples
                          : (std::max(1000, spec.hrWindowMs * spec.samplingRateHz / 1000) * 3) / 2;
    ProcessingResult last;
    for (int sequence = 0; sequence < count; ++sequence) {
        qint64 raw = 0;
        if (spec.useSimulator) {
            bool isGap = false;
            raw = simulator.sampleValue(sequence, &isGap);
            if (isGap) {
                processor->noteGap();
                continue;
            }
        } else {
            const double seconds = static_cast<double>(sequence) / spec.samplingRateHz;
            raw = static_cast<qint64>(std::llround(
                2048.0 + 650.0 * std::sin(2.0 * 3.14159265358979323846
                                         * spec.sineBpm / 60.0 * seconds)));
            raw = std::clamp<qint64>(raw, 0, 4095);
        }
        last = processor->processSample({
            sequence,
            kSampleStartUtcMs + (static_cast<qint64>(sequence) * 1000LL) / spec.samplingRateHz,
            raw,
            true
        });
    }
    return last;
}

QJsonObject resultToJson(const ProcessingResult &result)
{
    const QJsonObject window{
        {QStringLiteral("first_source_seq"), result.analysisWindow.firstSourceSeq},
        {QStringLiteral("last_source_seq"), result.analysisWindow.lastSourceSeq},
        {QStringLiteral("first_sampled_at_utc_ms"), result.analysisWindow.firstSampledAtUtcMs},
        {QStringLiteral("last_sampled_at_utc_ms"), result.analysisWindow.lastSampledAtUtcMs},
        {QStringLiteral("sample_count"), result.analysisWindow.sampleCount}
    };
    QJsonArray issueKeys;
    for (SignalIssue issue : result.quality.issues) {
        issueKeys.append(signalIssueKey(issue));
    }
    const QJsonObject quality{
        {QStringLiteral("score"), result.quality.score},
        {QStringLiteral("level"), qualityLevelKey(result.quality.level)},
        {QStringLiteral("message"), result.quality.message},
        {QStringLiteral("issues"), issueKeys},
        {QStringLiteral("ac_rms"), result.quality.acRms},
        {QStringLiteral("noise_ratio"), result.quality.noiseRatio},
        {QStringLiteral("rhythm_consistency"), result.quality.rhythmConsistency},
        {QStringLiteral("detected_beats"), result.quality.detectedBeats}
    };
    const QJsonObject heartRate{
        {QStringLiteral("status"), heartRateStatusKey(result.heartRate.status)},
        {QStringLiteral("bpm"), result.heartRate.bpm ? QJsonValue(*result.heartRate.bpm)
                                                       : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("reason"), signalIssueKey(result.heartRate.issue)},
        {QStringLiteral("message"), result.heartRate.message}
    };
    return {
        {QStringLiteral("result_index"), static_cast<qint64>(result.resultIndex)},
        {QStringLiteral("source_seq"), result.sourceSeq},
        {QStringLiteral("sampled_at_utc_ms"), result.sampledAtUtcMs},
        {QStringLiteral("raw_adc"), result.rawAdc},
        {QStringLiteral("filtered_adc"), result.filteredAdc},
        {QStringLiteral("algorithm_version"), result.algorithmVersion},
        {QStringLiteral("config_snapshot_id"), result.configSnapshotId},
        {QStringLiteral("config_version_no"), result.configVersionNo},
        {QStringLiteral("analysis_window"), window},
        {QStringLiteral("quality"), quality},
        {QStringLiteral("heart_rate"), heartRate}
    };
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("pulselab_signal_reference"));

    QString outputPath;
    const QStringList arguments = QCoreApplication::arguments();
    bool probe = false;
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--output") && i + 1 < arguments.size()) {
            outputPath = arguments.at(++i);
        } else if (arguments.at(i) == QStringLiteral("--probe")) {
            probe = true;
        }
    }

    if (probe) {
        QTextStream out(stdout);
        const QVector<VariantSpec> variants{
            {QStringLiteral("rest100_none"), 100, pulselab::domain::FilterMethod::None, 1},
            {QStringLiteral("rest100_average5"), 100, pulselab::domain::FilterMethod::MovingAverage, 5},
            {QStringLiteral("rest100_median5"), 100, pulselab::domain::FilterMethod::MovingMedian, 5},
            {QStringLiteral("rest100_average51"), 100, pulselab::domain::FilterMethod::MovingAverage, 51},
            {QStringLiteral("rest100_median51"), 100, pulselab::domain::FilterMethod::MovingMedian, 51},
            {QStringLiteral("rest100_window4000"), 100, pulselab::domain::FilterMethod::MovingAverage, 5, 4000},
            {QStringLiteral("rest100_window30000"), 100, pulselab::domain::FilterMethod::MovingAverage, 5, 30000},
            {QStringLiteral("rest25_average5"), 25, pulselab::domain::FilterMethod::MovingAverage, 5},
            {QStringLiteral("rest25_none"), 25, pulselab::domain::FilterMethod::None, 1},
            {QStringLiteral("rest25_median5"), 25, pulselab::domain::FilterMethod::MovingMedian, 5},
            {QStringLiteral("rest250_average5"), 250, pulselab::domain::FilterMethod::MovingAverage, 5},
            {QStringLiteral("fast25_average5"), 25, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::NormalFast},
            {QStringLiteral("rest50_average5"), 50, pulselab::domain::FilterMethod::MovingAverage, 5},
            {QStringLiteral("fast50_average5"), 50, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::NormalFast},
            {QStringLiteral("rest200_average5"), 200, pulselab::domain::FilterMethod::MovingAverage, 5},
            {QStringLiteral("fast250_median5"), 250, pulselab::domain::FilterMethod::MovingMedian, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::NormalFast},
            {QStringLiteral("noisy25_average5"), 25, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::Noisy},
            {QStringLiteral("poor25_average5"), 25, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::PoorContact},
            {QStringLiteral("noisy250_average5"), 250, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::Noisy},
            {QStringLiteral("noisy100_none"), 100, pulselab::domain::FilterMethod::None, 1,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::Noisy},
            {QStringLiteral("noisy100_median5"), 100, pulselab::domain::FilterMethod::MovingMedian, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::Noisy},
            {QStringLiteral("noisy100_average51"), 100, pulselab::domain::FilterMethod::MovingAverage, 51,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::Noisy},
            {QStringLiteral("poor100_none"), 100, pulselab::domain::FilterMethod::None, 1,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::PoorContact},
            {QStringLiteral("poor100_median5"), 100, pulselab::domain::FilterMethod::MovingMedian, 5,
             8000, 50, 180, true, pulselab::datasource::SimulationScenario::PoorContact},
            {QStringLiteral("sine30_100"), 100, pulselab::domain::FilterMethod::MovingAverage, 5,
             4000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 30.0},
            {QStringLiteral("sine240_100"), 100, pulselab::domain::FilterMethod::MovingAverage, 5,
             4000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 240.0},
            {QStringLiteral("sine30_100_median"), 100, pulselab::domain::FilterMethod::MovingMedian, 5,
             4000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 30.0},
            {QStringLiteral("sine240_100_median"), 100, pulselab::domain::FilterMethod::MovingMedian, 5,
             4000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 240.0},
            {QStringLiteral("sine30_25"), 25, pulselab::domain::FilterMethod::MovingAverage, 5,
             8000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 30.0},
            {QStringLiteral("sine240_250"), 250, pulselab::domain::FilterMethod::MovingAverage, 5,
             4000, 30, 240, false, pulselab::datasource::SimulationScenario::NormalRest, 240.0}
        };
        for (const VariantSpec &variant : variants) {
            const ProcessingResult result = runVariant(variant);
            out << variant.name << '\t' << heartRateStatusKey(result.heartRate.status) << '\t'
                << (result.heartRate.bpm ? QString::number(*result.heartRate.bpm, 'f', 2)
                                         : QStringLiteral("-"))
                << "\tbpm\tscore=" << QString::number(result.quality.score, 'f', 1)
                << "\tac=" << QString::number(result.quality.acRms, 'f', 2)
                << "\tnoise=" << QString::number(result.quality.noiseRatio, 'f', 3)
                << "\trhythm=" << QString::number(result.quality.rhythmConsistency, 'f', 2)
                << "\tbeats=" << result.quality.detectedBeats
                << "\treason=" << heartRateStatusKey(result.heartRate.status) << ':'
                << signalIssueKey(result.heartRate.issue) << '\n';
        }
        return 0;
    }

    const ProcessingContext context{1, 1, pulselab::domain::defaultAcquisitionConfig()};
    const QVector<ScenarioSpec> specs{
        {pulselab::datasource::SimulationScenario::NormalRest, 72.0, "VALID"},
        {pulselab::datasource::SimulationScenario::NormalFast, 112.0, "VALID"},
        {pulselab::datasource::SimulationScenario::PoorContact, 74.0, "INVALID"},
        {pulselab::datasource::SimulationScenario::Noisy, 78.0, "INVALID"},
        {pulselab::datasource::SimulationScenario::NoSignal, 77.0, "INVALID"},
        {pulselab::datasource::SimulationScenario::Dropouts, 72.0, "INVALID"}
    };

    QJsonArray samples;
    for (const ScenarioSpec &spec : specs) {
        pulselab::datasource::SimulationOptions options;
        options.samplingRateHz = 100;
        options.seed = 20261225ULL;
        options.scenario = spec.scenario;
        pulselab::datasource::SimulatedDataSource source(options);
        auto processor = SignalProcessor::create(context);
        if (!processor) {
            return 2;
        }
        ProcessingResult last;
        int processed = 0;
        for (qint64 sequence = 0; sequence < 800; ++sequence) {
            bool isGap = false;
            const int raw = source.sampleValue(sequence, &isGap);
            if (isGap) {
                processor->noteGap();
                continue;
            }
            last = processor->processSample({
                sequence,
                kSampleStartUtcMs + (sequence * 1000LL) / options.samplingRateHz,
                raw,
                true
            });
            ++processed;
        }
        QJsonObject entry{
            {QStringLiteral("scenario_key"), pulselab::datasource::scenarioKey(spec.scenario)},
            {QStringLiteral("scenario_label"), pulselab::datasource::scenarioLabel(spec.scenario)},
            {QStringLiteral("origin"), QStringLiteral("SIMULATED")},
            {QStringLiteral("synthetic"), true},
            {QStringLiteral("sampling_rate_hz"), options.samplingRateHz},
            {QStringLiteral("seed"), QString::number(options.seed)},
            {QStringLiteral("requested_source_samples"), 800},
            {QStringLiteral("processed_source_samples"), processed},
            {QStringLiteral("nominal_generator_bpm"), spec.nominalBpm},
            {QStringLiteral("expected_disposition"), QString::fromLatin1(spec.expectedDisposition)},
            {QStringLiteral("last_result"), resultToJson(last)}
        };
        samples.append(entry);
    }

    const QJsonObject document{
        {QStringLiteral("sample_id"), QStringLiteral("signal-processing-reference-v1")},
        {QStringLiteral("notice"),
         QStringLiteral("合成/去标识工程验证样例，不来自真实受测者，不用于医疗诊断。")},
        {QStringLiteral("algorithm_version"), QString::fromLatin1(kSignalAlgorithmVersion)},
        {QStringLiteral("config_snapshot_id"), context.configSnapshotId},
        {QStringLiteral("config_version_no"), context.configVersionNo},
        {QStringLiteral("config"),
         QJsonObject{
             {QStringLiteral("sampling_rate_hz"), context.config.samplingRateHz},
             {QStringLiteral("filter_method"), pulselab::domain::filterMethodKey(context.config.filterMethod)},
             {QStringLiteral("filter_window_samples"), context.config.filterWindowSamples},
             {QStringLiteral("hr_window_ms"), context.config.hrWindowMs},
             {QStringLiteral("hr_lower_bpm"), context.config.hrLowerBpm},
             {QStringLiteral("hr_upper_bpm"), context.config.hrUpperBpm}
         }},
        {QStringLiteral("samples"), samples}
    };
    const QByteArray bytes = QJsonDocument(document).toJson(QJsonDocument::Indented);
    if (outputPath.isEmpty()) {
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly)) {
            return 3;
        }
        output.write(bytes);
        output.close();
        return 0;
    }
    QFile output(outputPath);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream(stderr) << "Cannot write reference output: " << outputPath << '\n';
        return 3;
    }
    output.write(bytes);
    output.close();
    return 0;
}
