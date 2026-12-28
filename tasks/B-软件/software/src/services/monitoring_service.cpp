#include "services/monitoring_service.h"

#include "datasource/replay_source.h"
#include "datasource/esp32_source.h"
#include <QQueue>
#include <QJsonDocument>
#include <QSqlQuery>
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
        || (request.device.origin == "REAL" ? (request.port.isEmpty() || !request.replayPath.isEmpty()
            || request.device.deviceCode != "PLS00001") : request.device.origin != "SIMULATED" || !request.port.isEmpty() || request.checkOnly)
        || request.durationSeconds < 0 || request.durationSeconds > 86400
        || request.configSnapshotId < 1) {
        if (error) {
            *error = QStringLiteral("请检查受测者、来源、端口、设备和配置快照。");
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
    m_confirmed.store(false);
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
        m_snapshot.origin = request.device.origin;
        m_snapshot.durationSeconds = request.durationSeconds;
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

bool MonitoringService::checkHardware(Esp32Source &link,MonitorSnapshot &view,storage::StorageRepository &repo)
{
    // 校准和预览均不写入正式会话，校准成功后仍用同一串口重新启采。
    const bool preview=m_request.checkOnly;
    const int hz=view.samplingRateHz;
    storage::CalibrationRecord record;
    record.deviceId=m_request.device.id;
    record.operatorLabel="PulseLab";
    record.startedAtUtcMs=QDateTime::currentMSecsSinceEpoch();
    record.protocolVersion="1";
    record.firmwareVersion=link.firmware;
    record.parametersJson=QString::fromUtf8(QJsonDocument(QJsonObject{
        {"hz",hz},{"port",m_request.port},{"settleMs",3000},{"windowMs",10000}}).toJson(QJsonDocument::Compact));
    view.state=preview?"PREVIEW":"CHECKING";
    view.message=preview?"实时预览，不写入测量数据":"信号检查：先稳定 3 秒，再检查 10 秒。";
    view.recentPoints.clear();
    publish(view);
    QEventLoop loop;
    QTimer timer;
    QElapsedTimer age;
    QString outcome;
    int n=0,lo=4095,hi=0;
    qint64 firstUs=-1;
    QObject::connect(&link,&DataSource::sourceError,&loop,[&](const QString &msg){
        outcome="LINK";view.message=msg;loop.quit();
    });
    QObject::connect(&link,&DataSource::batchGenerated,&loop,[&](const DataBatch &batch){
        if(!batch.gaps.isEmpty())view.recentPoints.clear();
        for(const auto &s:batch.samples){
            if(!outcome.isEmpty())break;
            view.recentPoints.append({double(s.rawAdc),double(s.rawAdc),false});
            if(view.recentPoints.size()>420)view.recentPoints.removeFirst();
            if(preview){
                ++n;
                if(n==1)firstUs=s.deviceUs;
                if(n>1 && s.deviceUs>firstUs)view.measuredHz=(n-1)*1000000./(s.deviceUs-firstUs);
                view.samplesReceived=n;
                view.message="实板原码预览 · 不入库。结束预览后可开始校准。";
                continue;
            }
            if(age.elapsed()<3000)continue;
            if(!s.reliable || !batch.gaps.isEmpty())outcome="STREAM";
            else if(s.rawAdc==0 || s.rawAdc==4095)outcome="CLIP";
            if(n%hz==0){
                if(firstUs>=0 && qAbs(1000000./(s.deviceUs-firstUs)-1)>0.02)outcome="TIMING";
                firstUs=s.deviceUs;
            }
            lo=qMin(lo,int(s.rawAdc));hi=qMax(hi,int(s.rawAdc));
            if(++n>=10*hz+1 && outcome.isEmpty())outcome=hi-lo<95?"WEAK":"REVIEW";
            if(!outcome.isEmpty())loop.quit();
        }
        view.elapsedMs=age.elapsed();
        if(!preview)view.message=QStringLiteral("校准 · 稳定 3 秒，检查 10 秒 · 已检查 %1 / %2 点").arg(n).arg(10*hz+1);
        publish(view);
    });
    QObject::connect(&timer,&QTimer::timeout,&loop,[&]{
        if(m_stopRequested.load())outcome="CANCEL";
        else if(!preview && age.elapsed()>=20000)outcome="TIMEOUT";
        if(!outcome.isEmpty())loop.quit();
    });
    timer.start(30);
    age.start();
    if(link.start())loop.exec();
    link.stop();
    timer.stop();
    QObject::disconnect(&link,nullptr,&loop,nullptr);
    if(outcome=="REVIEW"){
        view.state="REVIEW";
        view.message="请确认波形重复起伏且无明显干扰。30 秒内确认开始，或结束取消。";
        publish(view);
        age.restart();
        while(!m_confirmed.load() && !m_stopRequested.load() && age.elapsed()<30000)msleep(30);
        outcome=m_stopRequested.load()?"CANCEL":m_confirmed.load()?"CHECK_OK":"TIMEOUT";
    }
    if(!preview){
        record.finishedAtUtcMs=QDateTime::currentMSecsSinceEpoch();
        record.outcomeCode=outcome;
        record.note=QStringLiteral("信号检查 %1 点，%2").arg(n).arg(link.sourceLabel());
        storage::StorageError e;
        if(repo.insertCalibrationRecord(record,&e)<1){
            view.state="ERROR";view.message=e.message;publish(view);m_active.store(false);return false;
        }
    }
    view.elapsedMs=0;
    view.measuredHz=0;
    view.samplesReceived=0;
    view.recentPoints.clear();
    if(outcome=="CHECK_OK" && !m_stopRequested.load())return true;
    view.state=outcome=="CANCEL"?"STOPPED":"ERROR";
    view.message=outcome=="CANCEL"?"已取消，未创建正式会话。":
        !link.error.isEmpty()?link.error:"信号检查失败（"+outcome+"），检查探头与连接后重试。";
    publish(view);m_active.store(false);return false;
}

void MonitoringService::run()
{
    MonitorSnapshot view;
    {
        QMutexLocker lock(&m_snapshotMutex);
        view = m_snapshot;
    }
    auto clearLive = [&] {
        view.heartRateBpm.reset();
        view.qualityScore.reset();
        view.qualityGrade = "UNKNOWN";
        view.qualityMessage.clear();
        view.alertNotice.clear();
        view.heartRateStatus.clear();
        view.measuredHz = 0;
    };
    auto fail = [&](const QString &message, const QString &terminal = QStringLiteral("ABORTED")) {
        clearLive();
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
    const bool real = m_request.device.origin == "REAL";
    std::unique_ptr<DataSource> source;
    if (real) {
        const auto device = repo.device(m_request.device.id, &storageError);
        if (!device || device->origin != "REAL" || !device->isActive || device->deviceCode!=m_request.device.deviceCode) {
            fail("设备未登记或已被停用。"); return;
        }
        auto link=std::make_unique<Esp32Source>(m_request.port,loadedConfig.samplingRateHz);
        QString problem;
        view.message="正在连接 "+m_request.port+"，核对设备编号与采样率…";
        publish(view);
        if(!link->open(device->deviceCode,&problem)){fail(problem);return;}
        view.deviceName=device->deviceCode+" · "+m_request.port+" · "+link->firmware;
        view.samplingRateHz=loadedConfig.samplingRateHz;
        if(!checkHardware(*link,view,repo)) return;
        source=std::move(link);
    }
    const qint64 startedAt = QDateTime::currentMSecsSinceEpoch();
    storage::Session session;
    session.subjectId = m_request.subject.id;
    session.deviceId = m_request.device.id;
    session.origin = m_request.device.origin;
    session.inputMode = mode;
    session.configSnapshotId = storedSnapshot->id;
    session.algorithmVersion = QString::fromLatin1(kSignalAlgorithmVersion);
    session.appVersion = QStringLiteral("0.3.0");
    session.protocolVersion = QStringLiteral("未提供（SIMULATED 模拟数据）");
    session.firmwareVersion = QStringLiteral("未提供（SIMULATED 模拟数据）");
    session.sourceRef = m_request.replayPath.isEmpty()
        ? QStringLiteral("SIMULATED_GENERATOR") : m_request.replayPath;
    if(real){
        session.firmwareVersion=static_cast<Esp32Source*>(source.get())->firmware;
        session.protocolVersion="1";
        session.sourceRef=source->sourceLabel();
    }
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

    QString sourceError;
    if(real) {
        view.inputMode=mode;
        view.scenario=source->sourceLabel();
    } else if (mode == QStringLiteral("REPLAY")) {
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
    view.origin = session.origin;
    view.configVersionNo = storedSnapshot->versionNo;
    view.configSnapshotId = storedSnapshot->id;
    view.samplingRateHz = loadedConfig.samplingRateHz;
    view.ruleSummary = rule.enabled
        ? QStringLiteral("v%1 · < %2 / > %3 bpm · 持续 %4 ms · 冷却 %5 ms")
              .arg(rule.versionNo).arg(rule.lowerBpm, 0, 'f', 1).arg(rule.upperBpm, 0, 'f', 1)
              .arg(rule.minDurationMs).arg(rule.cooldownMs)
        : QStringLiteral("未启用规则；仅采集和处理");
    view.message = real ? view.deviceName : mode == QStringLiteral("REPLAY")
        ? QStringLiteral("正在回放明确标注为 SIMULATED 的样例；不访问真实设备。")
        : QStringLiteral("正在使用固定种子生成原始 ADC；不访问串口或真实传感器。");
    view.state = QStringLiteral("RUNNING");
    view.backlog = 0;
    view.pendingBatches = 0;
    publish(view);
    m_active.store(true);

    AlertEpisode alerts(rule);
    QHash<qint64, qint64> rawIds;
    QQueue<qint64> sequenceOrder;
    QQueue<int> amplitude;
    const int keep = loadedConfig.hrWindowMs*view.samplingRateHz/1000 + 4;
    QElapsedTimer clock;
    qint64 pausedMs=0, pauseAt=-1, rateStart=-1;
    int rateSamples=0;
    bool timedOut=false;
    auto elapsed=[&]() -> qint64 {
        return clock.isValid() ? (pauseAt<0 ? clock.elapsed() : pauseAt)-pausedMs : 0;
    };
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
        return real ? view.deviceName : mode == QStringLiteral("REPLAY")
            ? QStringLiteral("正在回放明确标注为 SIMULATED 的样例；不访问真实设备。")
            : QStringLiteral("正在使用固定种子生成原始 ADC；不访问串口或真实传感器。");
    };

    auto finish = [&](const QString &terminal) {
        clearLive();
        QSqlQuery totals(database->connection());
        totals.prepare("SELECT count(heart_rate_bpm),avg(heart_rate_bpm),min(heart_rate_bpm),max(heart_rate_bpm) FROM processed_results WHERE session_id=? AND result_status='OK'");
        totals.addBindValue(sessionId);
        if(totals.exec() && totals.next()){
            view.summary=totals.value(0).toLongLong()
                ? QStringLiteral("平均 %1 · 最低 %2 · 最高 %3 BPM").arg(totals.value(1).toDouble(),0,'f',1)
                  .arg(totals.value(2).toDouble(),0,'f',1).arg(totals.value(3).toDouble(),0,'f',1)
                : QStringLiteral("无有效脉率");
            view.summary+=QStringLiteral(" · 有效时长占比 %1% · 缺口 %2 处 · %3 秒")
                .arg(qMin(100.,100000.*view.validSamples/view.samplingRateHz/qMax<qint64>(1,view.elapsedMs)),0,'f',1)
                .arg(view.gapsDetected).arg(view.elapsedMs/1000.,0,'f',1);
        }
        view.state = terminal == QStringLiteral("COMPLETED") ? QStringLiteral("COMPLETED")
                                                             : QStringLiteral("STOPPED");
        view.message = terminal == QStringLiteral("COMPLETED")
            ? QStringLiteral("采集完成，已保存结果与告警。")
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
                             pauseAt=clock.elapsed();
                             clearLive();
                             processor->noteGap(); alerts.resetEpisode(); amplitude.clear();rateStart=-1;
                             view.recentPoints.clear();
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
                             if(pauseAt>=0){pausedMs+=clock.elapsed()-pauseAt;pauseAt=-1;}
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
                             view.recentPoints.clear();
                             amplitude.clear();rateStart=-1;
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
                             if(real)row.deviceTimeRaw=sample.deviceUs;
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
                             sequenceOrder.enqueue(batch.samples.at(i).sourceSeq);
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
                             gapRow.detail = real ? QStringLiteral("实板序号不连续，已按缺失范围断开波形。") : mode == QStringLiteral("REPLAY")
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
                             if(real){
                                 if(rateStart<0){rateStart=input.deviceUs;rateSamples=0;}
                                 else if(++rateSamples>=view.samplingRateHz){
                                     view.measuredHz=rateSamples*1000000./(input.deviceUs-rateStart);
                                     rateStart=input.deviceUs;rateSamples=0;
                                 }
                                 amplitude.enqueue(int(input.rawAdc));
                                 if(amplitude.size()>view.samplingRateHz)amplitude.dequeue();
                                 const auto mm=std::minmax_element(amplitude.cbegin(),amplitude.cend());
                                 adc.contactGood=input.reliable && input.rawAdc>0 && input.rawAdc<4095
                                     && (amplitude.size()<view.samplingRateHz || *mm.second-*mm.first>=95);
                             }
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
                             if(valid)++view.validSamples;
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
                         while(sequenceOrder.size()>keep) rawIds.remove(sequenceOrder.dequeue());
                         view.elapsedMs=elapsed();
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
        timedOut=m_request.durationSeconds>0 && elapsed()>=1000LL*m_request.durationSeconds;
        if (m_stopRequested.load() || timedOut) {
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
    clock.start();
    if (!source->start() && fatalError.isEmpty()) {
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
            view.elapsedMs=elapsed();
            view.recentPoints.clear();
            amplitude.clear();rateStart=-1;view.measuredHz=0;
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
            view.message = QStringLiteral("采集断流：连续 500 ms 未收到新样本；当前心率与信号质量已清空，恢复后须重新预热完整分析窗。");
            publish(view);
        }
    });
    while (fatalError.isEmpty() && !sourceFinished && !m_stopRequested.load()
           && !stopping && source->state() != SourceState::Finished && source->state() != SourceState::Stopped) {
        loop.exec();
    }
    stopWatch.stop();
    view.elapsedMs=elapsed();
    if (source->state() == SourceState::Running || source->state() == SourceState::Paused) {
        source->stop();
    }
    if(real && source->state()==SourceState::Error)source->stop();
    QObject::disconnect(source.get(), nullptr, nullptr, nullptr);
    const bool normal = fatalError.isEmpty() && (sourceFinished || timedOut);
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
