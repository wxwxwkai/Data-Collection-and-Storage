#include "services/monitoring_service.h"

#include "datasource/replay_source.h"
#include "datasource/simulated_data_source.h"
#include "processing/signal_processor.h"
#include "storage/database.h"
#include "storage/storage_repository.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QHash>
#include <QTimer>

#include <algorithm>

namespace pulselab::services {

namespace {

using namespace pulselab::datasource;
using namespace pulselab::processing;

class AlertEpisode final {
public:
    explicit AlertEpisode(const storage::AlertRule &rule) : m_rule(rule) {}

    // Returns the kind that becomes a persisted alert on this result, if any.
    QString step(const ProcessingResult &result)
    {
        if (!m_rule.enabled || result.heartRate.status != HeartRateStatus::Valid
            || !result.heartRate.bpm || !result.quality.acceptable()) {
            clear();
            return {};
        }
        const double bpm = *result.heartRate.bpm;
        QString kind;
        double threshold = 0.0;
        if (bpm < m_rule.lowerBpm) {
            kind = QStringLiteral("LOW_BPM");
            threshold = m_rule.lowerBpm;
        } else if (bpm > m_rule.upperBpm) {
            kind = QStringLiteral("HIGH_BPM");
            threshold = m_rule.upperBpm;
        } else {
            clear();
            return {};
        }
        const qint64 timestamp = result.sampledAtUtcMs;
        if (kind != m_kind) {
            m_kind = kind;
            m_threshold = threshold;
            m_episodeStart = timestamp;
            m_firedThisEpisode = false;
        }
        if (m_firedThisEpisode) {
            return {};
        }
        if (timestamp - m_episodeStart < m_rule.minDurationMs) {
            return {};
        }
        const qint64 &last = kind == QStringLiteral("LOW_BPM") ? m_lastLow : m_lastHigh;
        if (last >= 0 && timestamp - last < m_rule.cooldownMs) {
            return {};
        }
        m_firedThisEpisode = true;
        if (kind == QStringLiteral("LOW_BPM")) {
            m_lastLow = timestamp;
        } else {
            m_lastHigh = timestamp;
        }
        return kind;
    }

    // A stream interruption ends the current episode without consuming the
    // cooldown. Any resumed out-of-range reading must start a fresh,
    // fully-qualified episode; values from before the gap cannot extend it.
    void resetEpisode() { clear(); }

private:
    void clear()
    {
        m_kind.clear();
        m_episodeStart = 0;
        m_firedThisEpisode = false;
    }

    storage::AlertRule m_rule;
    QString m_kind;
    double m_threshold = 0.0;
    qint64 m_episodeStart = 0;
    bool m_firedThisEpisode = false;
    qint64 m_lastLow = -1;
    qint64 m_lastHigh = -1;
};

QString scenarioFromKey(const QString &key)
{
    for (SimulationScenario item : allScenarios()) {
        if (scenarioKey(item) == key) {
            return scenarioKey(item);
        }
    }
    return scenarioKey(SimulationScenario::NormalRest);
}

} // namespace

MonitoringService::MonitoringService(storage::Database &database, QObject *parent)
    : QThread(parent)
    , m_database(database)
{
}

MonitoringService::~MonitoringService()
{
    requestStop();
    if (isRunning()) {
        wait();
    }
}

bool MonitoringService::startMonitoring(const MonitorRequest &request, QString *error)
{
    if (isRunning() || m_active.load()) {
        if (error) {
            *error = QStringLiteral("已有一个采集线程在运行，请先停止当前会话。");
        }
        return false;
    }
    if (request.subject.id < 1 || !request.subject.isActive
        || request.device.id < 1 || !request.device.isActive
        || request.device.origin != QStringLiteral("SIMULATED")
        || request.configSnapshotId < 1) {
        if (error) {
            *error = QStringLiteral("请选择使用中的模拟受测者、模拟设备与已保存的配置快照。");
        }
        return false;
    }
    const domain::ConfigValidation validation = domain::validateAcquisitionConfig(request.config);
    if (!validation.ok()) {
        if (error) {
            *error = validation.message;
        }
        return false;
    }
    m_request = request;
    if (!request.replayPath.isEmpty() && !QFileInfo(request.replayPath).isFile()) {
        if (error) {
            *error = QStringLiteral("回放样例文件不存在。");
        }
        return false;
    }
    m_stopRequested.store(false);
    m_pauseRequested.store(false);
    m_active.store(true);
    {
        QMutexLocker lock(&m_snapshotMutex);
        m_snapshot = MonitorSnapshot{};
        m_snapshot.state = QStringLiteral("STARTING");
        m_snapshot.subjectAlias = request.subject.alias;
        m_snapshot.deviceName = request.device.displayName;
        m_snapshot.configVersionNo = request.configSnapshotId;
        m_snapshot.ruleVersionNo = request.configSnapshotId;
    }
    start();
    return true;
}

void MonitoringService::requestPause() { m_pauseRequested.store(true); }
void MonitoringService::requestResume() { m_pauseRequested.store(false); }
void MonitoringService::requestStop() { m_stopRequested.store(true); }

MonitorSnapshot MonitoringService::snapshot() const
{
    QMutexLocker lock(&m_snapshotMutex);
    return m_snapshot;
}

void MonitoringService::publish(const MonitorSnapshot &snapshot)
{
    QMutexLocker lock(&m_snapshotMutex);
    m_snapshot = snapshot;
}

void MonitoringService::run()
{
    MonitorSnapshot view;
    {
        QMutexLocker lock(&m_snapshotMutex);
        view = m_snapshot;
    }
    auto fail = [&](const QString &message, const QString &terminal = QStringLiteral("ABORTED")) {
        view.state = QStringLiteral("ERROR");
        view.message = message;
        view.backlog = 0;
        view.pendingBatches = 0;
        publish(view);
        m_active.store(false);
        return terminal;
    };

    // StorageLocations::fromRoot stores the database at <root>/db/pulselab.sqlite3.
    // The worker must reopen that same root, not the directory above it.
    const QString workerRoot = QDir(QFileInfo(m_database.filePath()).absolutePath())
                                   .absoluteFilePath(QStringLiteral(".."));
    storage::StorageError storageError;
    std::unique_ptr<storage::Database> database = storage::Database::open(
        storage::StorageLocations::fromRoot(QDir::cleanPath(workerRoot)), &storageError);
    if (!database) {
        fail(QStringLiteral("工作线程无法打开本地数据库：%1").arg(storageError.message));
        return;
    }
    storage::StorageRepository repo(*database);
    const std::optional<storage::ConfigSnapshot> storedSnapshot =
        repo.configSnapshot(m_request.configSnapshotId, &storageError);
    if (!storedSnapshot) {
        fail(QStringLiteral("配置快照不存在或无法读取：%1").arg(storageError.message));
        return;
    }
    domain::AcquisitionConfig loadedConfig;
    QString configError;
    if (!domain::configFromStoredParts(
            static_cast<int>(storedSnapshot->samplingRateHz), storedSnapshot->filterMethod,
            storedSnapshot->filterParamsJson, storedSnapshot->hrWindowMs,
            storedSnapshot->hrParamsJson, &loadedConfig, &configError)) {
        fail(QStringLiteral("配置快照无法重放：%1").arg(configError));
        return;
    }

    storage::AlertRule rule;
    const std::optional<storage::AlertRule> storedRule = repo.latestAlertRule(&storageError);
    if (storedRule) {
        rule = *storedRule;
        view.ruleVersionNo = rule.versionNo;
    } else if (storageError.code.isEmpty()) {
        rule.enabled = false;
        view.ruleVersionNo = 0;
    } else {
        fail(QStringLiteral("读取告警规则失败：%1").arg(storageError.message));
        return;
    }
    const QString mode = m_request.replayPath.isEmpty() ? QStringLiteral("LIVE")
                                                        : QStringLiteral("REPLAY");
    const qint64 startedAt = QDateTime::currentMSecsSinceEpoch();
    storage::Session session;
    session.subjectId = m_request.subject.id;
    session.deviceId = m_request.device.id;
    session.origin = QStringLiteral("SIMULATED");
    session.inputMode = mode;
    session.configSnapshotId = storedSnapshot->id;
    session.algorithmVersion = QString::fromLatin1(kSignalAlgorithmVersion);
    session.appVersion = QStringLiteral("0.3.0");
    session.protocolVersion = QStringLiteral("未提供（SIMULATED 模拟数据）");
    session.firmwareVersion = QStringLiteral("未提供（SIMULATED 模拟数据）");
    session.sourceRef = m_request.replayPath.isEmpty()
        ? QStringLiteral("SIMULATED_GENERATOR") : m_request.replayPath;
    session.startedAtUtcMs = startedAt;
    session.status = QStringLiteral("RUNNING");
    const qint64 sessionId = repo.insertSession(session, &storageError);
    if (sessionId < 0) {
        fail(QStringLiteral("创建采集会话失败：%1").arg(storageError.message));
        return;
    }

    ProcessingContext context;
    context.configSnapshotId = storedSnapshot->id;
    context.configVersionNo = storedSnapshot->versionNo;
    context.config = loadedConfig;
    QString processorError;
    std::optional<SignalProcessor> processor = SignalProcessor::create(context, &processorError);
    if (!processor) {
        repo.finishSession(sessionId, QStringLiteral("ABORTED"),
                           QDateTime::currentMSecsSinceEpoch(), nullptr);
        fail(QStringLiteral("创建信号处理器失败：%1").arg(processorError));
        return;
    }

    std::unique_ptr<DataSource> source;
    QString sourceError;
    if (mode == QStringLiteral("REPLAY")) {
        source = ReplaySource::fromFile(m_request.replayPath, &sourceError);
        if (!source) {
            repo.finishSession(sessionId, QStringLiteral("ABORTED"),
                               QDateTime::currentMSecsSinceEpoch(), nullptr);
            fail(QStringLiteral("读取回放样例失败：%1").arg(sourceError));
            return;
        }
        const auto *replay = static_cast<ReplaySource *>(source.get());
        if (replay->samplingRateHz() != loadedConfig.samplingRateHz) {
            repo.finishSession(sessionId, QStringLiteral("ABORTED"),
                               QDateTime::currentMSecsSinceEpoch(), nullptr);
            fail(QStringLiteral("回放采样率 %1 Hz 与固化配置 %2 Hz 不一致。")
                     .arg(replay->samplingRateHz()).arg(loadedConfig.samplingRateHz));
            return;
        }
        view.inputMode = mode;
        view.scenario = replay->scenarioKey();
    } else {
        SimulationOptions options;
        options.samplingRateHz = loadedConfig.samplingRateHz;
        options.seed = m_request.seed;
        options.scenario = SimulationScenario::NormalRest;
        options.startUtcMs = 0; // wall-clock start inside the worker thread
        const QString canonical = scenarioFromKey(m_request.scenario);
        for (SimulationScenario item : allScenarios()) {
            if (scenarioKey(item) == canonical) {
                options.scenario = item;
                break;
            }
        }
        source = std::make_unique<SimulatedDataSource>(options);
        view.inputMode = mode;
        view.scenario = scenarioKey(options.scenario);
    }
    view.sessionId = sessionId;
    view.origin = QStringLiteral("SIMULATED");
    view.configVersionNo = storedSnapshot->versionNo;
    view.configSnapshotId = storedSnapshot->id;
    view.samplingRateHz = loadedConfig.samplingRateHz;
    view.ruleSummary = rule.enabled
        ? QStringLiteral("v%1 · < %2 / > %3 bpm · 持续 %4 ms · 冷却 %5 ms")
              .arg(rule.versionNo).arg(rule.lowerBpm, 0, 'f', 1).arg(rule.upperBpm, 0, 'f', 1)
              .arg(rule.minDurationMs).arg(rule.cooldownMs)
        : QStringLiteral("未启用规则；仅采集和处理");
    view.message = mode == QStringLiteral("REPLAY")
        ? QStringLiteral("正在回放明确标注为 SIMULATED 的样例；不访问真实设备。")
        : QStringLiteral("正在使用固定种子生成原始 ADC；不访问串口或真实传感器。");
    view.state = QStringLiteral("RUNNING");
    view.backlog = 0;
    view.pendingBatches = 0;
    publish(view);
    m_active.store(true);

    AlertEpisode alerts(rule);
    QHash<qint64, qint64> rawIds;
    QString lastStoredStatus;
    const int resultStride = std::max(1, loadedConfig.samplingRateHz / 4);
    qint64 resultCounter = 0;
    QString fatalError;
    bool stopping = false;
    bool sourceFinished = false;
    bool streamTimedOut = false;
    bool streamRecovering = false;
    QElapsedTimer sampleAge;
    sampleAge.start();
    constexpr qint64 kNoSampleTimeoutMs = 500;

    const auto activeMessage = [&]() {
        return mode == QStringLiteral("REPLAY")
            ? QStringLiteral("正在回放明确标注为 SIMULATED 的样例；不访问真实设备。")
            : QStringLiteral("正在使用固定种子生成原始 ADC；不访问串口或真实传感器。");
    };

    auto finish = [&](const QString &terminal) {
        view.state = terminal == QStringLiteral("COMPLETED") ? QStringLiteral("COMPLETED")
                                                             : QStringLiteral("STOPPED");
        view.message = terminal == QStringLiteral("COMPLETED")
            ? QStringLiteral("回放已完成并结束会话；结果与告警已提交本地数据库。")
            : QStringLiteral("已停止并收尾会话；未完成窗口不生成心率结果。");
        view.backlog = 0;
        view.pendingBatches = 0;
        publish(view);
    };

    QObject::connect(source.get(), &DataSource::sourceError, source.get(),
                     [&](const QString &message) {
                         if (fatalError.isEmpty()) {
                             fatalError = message;
                         }
                     }, Qt::DirectConnection);
    QObject::connect(source.get(), &DataSource::stateChanged, source.get(),
                     [&](SourceState state, const QString &reason) {
                         if (state == SourceState::Finished) {
                             sourceFinished = true;
                         } else if (state == SourceState::Paused) {
                             view.state = QStringLiteral("PAUSED");
                             if (streamTimedOut) {
                                 view.message = QStringLiteral("采集断流后已暂停；当前心率与信号质量保持清空，恢复后须重新预热。");
                             } else if (streamRecovering) {
                                 view.message = QStringLiteral("采集恢复后已暂停；继续采集后完成重新预热。");
                             } else {
                                 view.message = reason.isEmpty() ? QStringLiteral("采集已暂停，定时器停止产生样本。") : reason;
                             }
                             publish(view);
                         } else if (state == SourceState::Running) {
                             sampleAge.restart();
                             view.state = QStringLiteral("RUNNING");
                             if (!streamTimedOut && !streamRecovering) {
                                 view.message = activeMessage();
                             }
                             publish(view);
                         } else if (state == SourceState::Error) {
                             fatalError = reason.isEmpty() ? QStringLiteral("数据源发生错误。") : reason;
                         }
                     }, Qt::DirectConnection);

    QObject::connect(source.get(), &DataSource::batchGenerated, source.get(),
                     [&](const DataBatch &batch) {
                         if (!fatalError.isEmpty()) {
                             return;
                         }
                         ++view.pendingBatches;
                         const qint64 now = QDateTime::currentMSecsSinceEpoch();
                         view.samplesReceived += batch.samples.size();
                         if (!batch.samples.isEmpty()) {
                             sampleAge.restart();
                             if (streamTimedOut) {
                                 streamTimedOut = false;
                                 streamRecovering = true;
                                 alerts.resetEpisode();
                                 view.message = QStringLiteral("采集已恢复：正在重新预热完整分析窗，当前值不沿用断流前的数据。");
                             }
                         }
                         if (!batch.gaps.isEmpty()) {
                             processor->noteGap();
                             alerts.resetEpisode();
                         }
                         QVector<storage::RawSample> rawRows;
                         rawRows.reserve(batch.samples.size());
                         for (const SourceSample &sample : batch.samples) {
                             storage::RawSample row;
                             row.sourceSeq = sample.sourceSeq;
                             row.sampledAtUtcMs = sample.sampledAtUtcMs;
                             row.receivedAtUtcMs = now;
                             row.rawAdc = sample.rawAdc;
                             row.deviceStatusRaw = sample.deviceStatus;
                             rawRows.append(row);
                         }
                         QVector<qint64> insertedRaw;
                         storage::StorageError error;
                         if (!repo.appendRawSamples(sessionId, rawRows, &insertedRaw, &error)) {
                             fatalError = QStringLiteral("原始样本落库失败：%1").arg(error.message);
                             return;
                         }
                         for (int i = 0; i < batch.samples.size(); ++i) {
                             rawIds.insert(batch.samples.at(i).sourceSeq, insertedRaw.at(i));
                         }
                         view.rawPersisted += insertedRaw.size();

                         // Persist every discontinuity received from the source.
                         // after_sample_id links to the last raw row before the
                         // missing range when that row is available in this session.
                         for (const SourceGap &gap : batch.gaps) {
                             storage::AcquisitionGap gapRow;
                             gapRow.sessionId = sessionId;
                             if (gap.missingFromSeq > 0) {
                                 const auto after = rawIds.constFind(gap.missingFromSeq - 1);
                                 if (after != rawIds.cend()) {
                                     gapRow.afterSampleId = after.value();
                                 }
                             }
                             gapRow.missingFromSeq = gap.missingFromSeq;
                             gapRow.missingToSeq = gap.missingToSeq;
                             gapRow.startedAtUtcMs = gap.startedAtUtcMs;
                             gapRow.endedAtUtcMs = gap.endedAtUtcMs;
                             gapRow.kind = mode == QStringLiteral("REPLAY")
                                 ? QStringLiteral("REPLAY_MISSING") : QStringLiteral("SEQ_GAP");
                             gapRow.detail = mode == QStringLiteral("REPLAY")
                                 ? QStringLiteral("回放样例显式声明的 SIMULATED 缺失序号区间；没有补零或改写为实测。")
                                 : QStringLiteral("合成数据源在场景中模拟的缺失序号区间；没有补零或改写为实测。");
                             storage::StorageError gapError;
                             if (repo.insertAcquisitionGap(gapRow, &gapError) < 0) {
                                 fatalError = QStringLiteral("采集缺口落库失败：%1").arg(gapError.message);
                                 return;
                             }
                             ++view.gapsDetected;
                         }

                         QVector<storage::ProcessedSample> filteredRows;
                         QVector<storage::ProcessedResult> resultRows;
                         QVector<int> pendingAlertKinds;
                         QVector<int> pendingAlertResultIndexes;
                         QVector<double> pendingThresholds;
                         filteredRows.reserve(batch.samples.size());
                         for (int i = 0; i < batch.samples.size(); ++i) {
                             const SourceSample &input = batch.samples.at(i);
                             AdcSample adc;
                             adc.sourceSeq = input.sourceSeq;
                             adc.sampledAtUtcMs = input.sampledAtUtcMs;
                             adc.rawAdc = input.rawAdc;
                             const ProcessingResult result = processor->processSample(adc);
                             storage::ProcessedSample processed;
                             processed.rawSampleId = insertedRaw.at(i);
                             processed.filteredValue = result.filteredAdc;
                             processed.configSnapshotId = storedSnapshot->id;
                             processed.algorithmVersion = QString::fromLatin1(kSignalAlgorithmVersion);
                             processed.computedAtUtcMs = now;
                             filteredRows.append(processed);

                             const bool valid = result.heartRate.status == HeartRateStatus::Valid
                                 && result.heartRate.bpm && result.quality.acceptable();
                             const QString status = valid ? QStringLiteral("OK") : QStringLiteral("INVALID");
                             const QString firedKind = alerts.step(result);
                             const bool statusChanged = status != lastStoredStatus;
                             const bool persistResult = statusChanged || (++resultCounter % resultStride == 0)
                                 || !firedKind.isEmpty();
                             MonitorPoint point;
                             point.rawAdc = static_cast<double>(input.rawAdc);
                             point.filteredAdc = result.filteredAdc;
                             point.heartRateValid = valid;
                             view.recentPoints.append(point);
                             if (view.recentPoints.size() > 420) {
                                 view.recentPoints.remove(0, view.recentPoints.size() - 420);
                             }
                             view.heartRateStatus = valid ? QStringLiteral("VALID")
                                 : (result.heartRate.status == HeartRateStatus::Calculating
                                        ? QStringLiteral("CALCULATING") : QStringLiteral("INVALID"));
                             view.qualityGrade = qualityLevelKey(result.quality.level);
                             view.qualityScore = result.quality.score;
                             view.qualityMessage = result.quality.message.isEmpty()
                                 ? result.heartRate.message : result.quality.message;
                             if (valid) {
                                 view.heartRateBpm = *result.heartRate.bpm;
                                 if (streamRecovering) {
                                     streamRecovering = false;
                                     view.message = activeMessage();
                                 }
                             } else {
                                 view.heartRateBpm.reset();
                             }
                             if (persistResult) {
                                 auto firstId = rawIds.constFind(result.analysisWindow.firstSourceSeq);
                                 auto lastId = rawIds.constFind(result.analysisWindow.lastSourceSeq);
                                 storage::ProcessedResult row;
                                 row.windowStartSampleId = firstId == rawIds.cend() ? insertedRaw.at(i) : firstId.value();
                                 row.windowEndSampleId = lastId == rawIds.cend() ? insertedRaw.at(i) : lastId.value();
                                 row.resultStatus = status;
                                 row.heartRateBpm = valid ? std::optional<double>(*result.heartRate.bpm) : std::nullopt;
                                 row.qualityScore = std::optional<double>(result.quality.score);
                                 row.qualityGrade = valid ? qualityLevelKey(result.quality.level)
                                                          : QStringLiteral("INVALID");
                                 row.qualityReason = result.quality.message;
                                 row.resultReason = result.heartRate.message;
                                 row.configSnapshotId = storedSnapshot->id;
                                 row.algorithmVersion = QString::fromLatin1(kSignalAlgorithmVersion);
                                 row.computedAtUtcMs = now;
                                 resultRows.append(row);
                                 if (!firedKind.isEmpty()) {
                                     pendingAlertKinds.append(firedKind == QStringLiteral("LOW_BPM") ? 0 : 1);
                                     pendingThresholds.append(firedKind == QStringLiteral("LOW_BPM")
                                                                  ? rule.lowerBpm : rule.upperBpm);
                                     pendingAlertResultIndexes.append(resultRows.size() - 1);
                                 }
                                 lastStoredStatus = status;
                             }
                         }
                         QVector<qint64> filteredIds;
                         if (!repo.appendProcessedSamples(sessionId, filteredRows, &filteredIds, &error)) {
                             fatalError = QStringLiteral("滤波样本落库失败：%1").arg(error.message);
                             return;
                         }
                         view.filteredPersisted += filteredIds.size();
                         QVector<qint64> resultIds;
                         if (!repo.appendProcessedResults(sessionId, resultRows, &resultIds, &error)) {
                             fatalError = QStringLiteral("处理结果落库失败：%1").arg(error.message);
                             return;
                         }
                         view.resultsPersisted += resultIds.size();
                         for (int k = 0; k < pendingAlertKinds.size() && k < resultIds.size(); ++k) {
                             storage::Alert alert;
                             alert.sessionId = sessionId;
                             const int resultIndex = pendingAlertResultIndexes.at(k);
                             if (resultIndex < 0 || resultIndex >= resultIds.size()) {
                                 fatalError = QStringLiteral("告警无法关联到已保存的处理结果。");
                                 return;
                             }
                             alert.resultId = resultIds.at(resultIndex);
                             alert.ruleId = rule.id;
                             alert.ruleVersion = rule.versionNo;
                             alert.alertKind = pendingAlertKinds.at(k) == 0
                                 ? QStringLiteral("LOW_BPM") : QStringLiteral("HIGH_BPM");
                             alert.thresholdBpm = pendingThresholds.at(k);
                             const storage::ProcessedResult &matched = resultRows.at(resultIndex);
                             alert.measuredBpm = matched.heartRateBpm.value_or(0.0);
                             alert.qualityGrade = matched.qualityGrade;
                             alert.triggeredAtUtcMs = matched.computedAtUtcMs;
                             if (repo.insertAlert(alert, &error) > 0) {
                                 ++view.alertsTriggered;
                                 view.alertNotice = alert.alertKind == QStringLiteral("LOW_BPM")
                                     ? QStringLiteral("低心率教学提示已触发；请在“异常告警”页确认。")
                                     : QStringLiteral("高心率教学提示已触发；请在“异常告警”页确认。");
                             } else {
                                 fatalError = QStringLiteral("告警记录写入失败：%1").arg(error.message);
                                 return;
                             }
                         }
                         --view.pendingBatches;
                         publish(view);
                         // A display ring is intentionally not persisted. Keep
                         // only recent points in the GUI poller, where sample
                         // loss cannot affect the durable raw/processed rows.
                     }, Qt::DirectConnection);

    QEventLoop loop;
    QTimer stopWatch;
    stopWatch.setInterval(25);
    QObject::connect(&stopWatch, &QTimer::timeout, &loop, [&] {
        if (stopping) {
            return;
        }
        if (m_stopRequested.load()) {
            stopping = true;
            source->stop();
        } else if (m_pauseRequested.load()) {
            if (source->state() == SourceState::Running) {
                source->pause();
            }
        } else if (source->state() == SourceState::Paused) {
            source->resume();
        }
    });
    stopWatch.start();
    sampleAge.restart();
    if (!source->start()) {
        fatalError = QStringLiteral("数据源无法启动。");
    }
    QObject::connect(&stopWatch, &QTimer::timeout, &loop, [&] {
        if (!fatalError.isEmpty()) {
            stopping = true;
            if (source->state() == SourceState::Running || source->state() == SourceState::Paused) {
                source->stop();
            }
            loop.quit();
        } else if (stopping || sourceFinished) {
            loop.quit();
        } else if (source->state() == SourceState::Running && !streamTimedOut
                   && !m_pauseRequested.load() && !m_stopRequested.load()
                   && sampleAge.elapsed() >= kNoSampleTimeoutMs) {
            streamTimedOut = true;
            streamRecovering = false;
            // Treat a silent source like an explicit gap: discard
            // in-flight filter/HR windows and end alert episodes.
            processor->noteGap();
            alerts.resetEpisode();
            view.heartRateBpm.reset();
            view.qualityScore.reset();
            view.qualityGrade = QStringLiteral("UNKNOWN");
            view.heartRateStatus = QStringLiteral("NO_DATA");
            view.qualityMessage = QStringLiteral("采集断流，当前信号质量已清空，等待新样本。");
            view.alertNotice.clear();
            view.message = QStringLiteral("采集断流：连续 500 ms 未收到新的合成样本；当前心率与信号质量已清空，恢复后须重新预热完整分析窗。");
            publish(view);
        }
    });
    while (fatalError.isEmpty() && !sourceFinished && !m_stopRequested.load()
           && !stopping && source->state() != SourceState::Finished && source->state() != SourceState::Stopped) {
        loop.exec();
    }
    stopWatch.stop();
    if (source->state() == SourceState::Running || source->state() == SourceState::Paused) {
        source->stop();
    }
    QObject::disconnect(source.get(), nullptr, nullptr, nullptr);
    const bool normal = fatalError.isEmpty() && sourceFinished;
    const QString terminal = !fatalError.isEmpty() ? QStringLiteral("ABORTED")
        : (normal ? QStringLiteral("COMPLETED") : QStringLiteral("INTERRUPTED"));
    storage::StorageError finishError;
    if (!repo.finishSession(sessionId, terminal, QDateTime::currentMSecsSinceEpoch(), &finishError)) {
        fatalError = QStringLiteral("会话收尾失败：%1").arg(finishError.message);
    }
    if (!fatalError.isEmpty()) {
        fail(fatalError);
    } else {
        finish(terminal);
    }
    m_active.store(false);
}

} // namespace pulselab::services
