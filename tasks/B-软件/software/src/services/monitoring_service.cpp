#include "services/monitoring_service.h"

#include "datasource/esp32_source.h"
#include <QQueue>
#include <QJsonDocument>
#include <QSqlQuery>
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

// 预览和正式采集使用相同的窗口、低幅检查与质量判定。预览只更新内存。
struct LiveAnalysis {
    QQueue<int> amplitude;
    qint64 rateStart=-1;
    int rateSamples=0;
    int reasonTicks=0;
    void reset(MonitorSnapshot &view) {
        view.resetReason.clear();reasonTicks=0;
        amplitude.clear();rateStart=-1;view.collected=0;view.detectedBeats=0;
        view.measuredHz=0;view.adcMin=view.adcMax=-1;
        view.heartRateBpm.reset();view.qualityScore.reset();
        view.recentPoints.clear();
    }
    ProcessingResult process(const SourceSample &input,SignalProcessor &processor,
                             MonitorSnapshot &view,bool real) {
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
            adc.contactGood=input.reliable;
        }
        amplitude.enqueue(int(input.rawAdc));
        if(amplitude.size()>view.samplingRateHz)amplitude.dequeue();
        const auto mm=std::minmax_element(amplitude.cbegin(),amplitude.cend());
        view.adcMin=*mm.first;view.adcMax=*mm.second;
        const ProcessingResult result = processor.processSample(adc);

        const bool valid = result.heartRate.status == HeartRateStatus::Valid
            && result.heartRate.bpm && result.quality.acceptable();

        MonitorPoint point;
        point.rawAdc = static_cast<double>(input.rawAdc);
        point.filteredAdc = result.filteredAdc;
        point.heartRateValid = valid;
        point.timeMs=input.sampledAtUtcMs;
        view.recentPoints.append(point);
        while(view.recentPoints.size()>8*view.samplingRateHz+1 ||
              point.timeMs-view.recentPoints.first().timeMs>8000)view.recentPoints.removeFirst();
        view.heartRateStatus = valid ? QStringLiteral("VALID")
            : (result.heartRate.status == HeartRateStatus::Calculating
                   ? QStringLiteral("CALCULATING") : QStringLiteral("INVALID"));
        view.qualityGrade = qualityLevelKey(result.quality.level);
        view.qualityScore = result.quality.score;
        view.qualityMessage = result.quality.message.isEmpty()
            ? result.heartRate.message : result.quality.message;

        // 一次界面刷新可能跨过多条采样，短暂保留原因，进度始终反映实际连续点数。
        if(result.transientMs>0){
            view.qualityScore.reset();
            view.alertNotice.clear();
        }
        if(result.resetWindow){
            view.resetReason=result.quality.message;
            reasonTicks=view.samplingRateHz;
            view.alertNotice.clear();
            view.qualityScore.reset();
        }else if(reasonTicks>0 && --reasonTicks==0){
            view.resetReason.clear();
        }
        view.collected=result.resetWindow?0:result.analysisWindow.sampleCount;
        view.detectedBeats=result.quality.detectedBeats;
        if(valid)view.heartRateBpm=*result.heartRate.bpm;
        else view.heartRateBpm.reset();
        return result;
    }
};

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
    if ((!request.checkOnly && (request.subject.id < 1 || !request.subject.isActive
                                || !storage::StorageRepository(m_database).subject(request.subject.id)))
        || request.device.id < 1 || !request.device.isActive
        || request.device.origin != "REAL" || request.port.trimmed().isEmpty()
        || request.device.deviceCode != "PLS00001"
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
    m_calibrationId=-1;
    m_confirmed.store(false);
    m_stopRequested.store(false);
    m_pauseRequested.store(false);
    m_active.store(true);
    {
        QMutexLocker lock(&m_snapshotMutex);
        m_pendingSubject.reset();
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

void MonitoringService::resetAfterLogout()
{
    requestStop();
    wait();
    QMutexLocker lock(&m_snapshotMutex);
    m_pendingSubject.reset();
    m_snapshot = MonitorSnapshot{};
    m_request = MonitorRequest{};
}

MonitorSnapshot MonitoringService::snapshot() const
{
    QMutexLocker lock(&m_snapshotMutex);
    return m_snapshot;
}

bool MonitoringService::beginCalibration(const storage::Subject &subject, int durationSeconds)
{
    if (!storage::StorageRepository(m_database).subject(subject.id)) return false;
    QMutexLocker lock(&m_snapshotMutex);
    if (!m_active.load() || m_snapshot.state != "PREVIEW" || m_pendingSubject
        || m_stopRequested.load() || m_pauseRequested.load() || !subject.isActive
        || subject.id < 1 || durationSeconds < 0 || durationSeconds > 86400) return false;
    m_pendingSubject = subject;
    m_pendingDuration = durationSeconds;
    return true;
}

void MonitoringService::publish(const MonitorSnapshot &snapshot)
{
    QMutexLocker lock(&m_snapshotMutex);
    m_snapshot = snapshot;
}

bool MonitoringService::checkHardware(Esp32Source &link,MonitorSnapshot &view,storage::StorageRepository &repo,const domain::AcquisitionConfig &cfg)
{
    // 校准和预览均不写入正式会话，校准成功后仍用同一串口重新启采。
    const bool preview=m_request.checkOnly;
    const int hz=view.samplingRateHz;
    const int target=cfg.checkSeconds*hz+1;
    const int analysisPoints=view.windowSamples;
    if(!preview)view.windowSamples=target;
    LiveAnalysis live;
    auto analysis=SignalProcessor::create({view.configSnapshotId,view.configVersionNo,cfg,true});
    if(!analysis){view.state="ERROR";view.message="无法初始化信号分析";publish(view);m_active.store(false);return false;}
    QElapsedTimer silence;
    silence.start();
    storage::CalibrationRecord record;
    record.deviceId=m_request.device.id;
    record.operatorLabel="PulseLab";
    record.startedAtUtcMs=QDateTime::currentMSecsSinceEpoch();
    record.protocolVersion="1";
    record.firmwareVersion=link.firmware;
    record.parametersJson=QString::fromUtf8(QJsonDocument(QJsonObject{
        {"hz",hz},{"port",m_request.port},{"settleMs",cfg.settleSeconds*1000},{"windowMs",cfg.checkSeconds*1000},
        {"minSpan",cfg.minSpan},{"rateTolerance",cfg.rateTolerance}}).toJson(QJsonDocument::Compact));
    view.state=preview?"PREVIEW":"CHECKING";
    view.message=preview?"正在预览实时波形":"正在检查采样质量";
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
        silence.restart();
        if(!batch.gaps.isEmpty()){live.reset(view);analysis->noteGap();view.gapsDetected+=batch.gaps.size();}
        for(const auto &s:batch.samples){
            if(!outcome.isEmpty())break;
            if(preview){
                live.process(s,*analysis,view,true);
                view.samplesReceived=++n;
                view.message="正在预览波形与脉率";
                continue;
            }
            view.recentPoints.append({double(s.rawAdc),double(s.rawAdc),false,s.sampledAtUtcMs});
            if(view.recentPoints.size()>8*hz+1)view.recentPoints.removeFirst();
            if(age.elapsed()<cfg.settleSeconds*1000)continue;
            if(!s.reliable || !batch.gaps.isEmpty())outcome="STREAM";
            else if(s.rawAdc==0 || s.rawAdc==4095)outcome="CLIP";
            if(n%hz==0){
                if(firstUs>=0){
                    view.measuredHz=hz*1000000./(s.deviceUs-firstUs);
                    if(qAbs(view.measuredHz/hz-1)>cfg.rateTolerance/100.)outcome="TIMING";
                }
                firstUs=s.deviceUs;
            }
            lo=qMin(lo,int(s.rawAdc));hi=qMax(hi,int(s.rawAdc));
            view.adcMin=lo;view.adcMax=hi;
            if(++n>=target && outcome.isEmpty())outcome=hi-lo<cfg.minSpan?"WEAK":"REVIEW";
            if(!outcome.isEmpty())loop.quit();
        }
        view.elapsedMs=age.elapsed();
        if(!preview){
            view.collected=n;
            view.message=n==0
                ? QStringLiteral("等待信号稳定，剩余 %1 秒").arg(qMax<qint64>(0,cfg.settleSeconds*1000-age.elapsed())/1000.,0,'f',1)
                : QStringLiteral("连续检查 %1 秒 · 请保持手指静止，检查结束后确认波形。").arg(cfg.checkSeconds);
        }
        publish(view);
    });
    QObject::connect(&timer,&QTimer::timeout,&loop,[&]{
        if(m_stopRequested.load())outcome="CANCEL";
        else if(!preview && age.elapsed()>=(cfg.settleSeconds+cfg.checkSeconds+7)*1000)outcome="TIMEOUT";
        else if(preview && m_pauseRequested.load() && link.state()==SourceState::Running){
            link.pause();
            if(link.state()==SourceState::Paused){
                live.reset(view);analysis->noteGap();
                view.state="PREVIEW_PAUSED";
                view.heartRateStatus.clear();
                view.message="预览已暂停，设备已停止采样。继续后重新预热。";
                publish(view);
            }
        }else if(preview && !m_pauseRequested.load() && link.state()==SourceState::Paused){
            link.resume();
            if(link.state()==SourceState::Running){
                silence.restart();view.state="PREVIEW";
                view.message="已继续预览，等待新样本。";publish(view);
            }
        }
        else if(preview && link.state()==SourceState::Running && silence.elapsed()>=500 && view.heartRateStatus!="NO_DATA"){
            live.reset(view);analysis->noteGap();view.heartRateStatus="NO_DATA";
            view.message="数据中断，请检查连接";publish(view);
        }
        if(preview && outcome.isEmpty() && view.state=="PREVIEW"){
            QMutexLocker lock(&m_snapshotMutex);
            if(m_pendingSubject){
                m_request.subject=*m_pendingSubject;
                m_request.durationSeconds=m_pendingDuration;
                m_pendingSubject.reset();
                outcome="CALIBRATE";
            }
        }
        if(!outcome.isEmpty())loop.quit();
    });
    timer.start(30);
    age.start();
    if(m_stopRequested.load())outcome="CANCEL";
    else if(link.start())loop.exec();
    link.stop();
    timer.stop();
    QObject::disconnect(&link,nullptr,&loop,nullptr);
    if(outcome=="REVIEW"){
        view.state="REVIEW";
        view.message="请确认波形重复起伏且无明显干扰。30 秒内确认开始，或结束取消。";
        publish(view);
        age.restart();
        int shown=0;
        while(!m_confirmed.load() && !m_stopRequested.load() && age.elapsed()<30000){
            const int remaining=30-int(age.elapsed()/1000);
            if(remaining!=shown){
                shown=remaining;
                view.message=QStringLiteral("波形是否稳定？请在 %1 秒内点击「确认并采集」，或取消校准。").arg(shown);
                publish(view);
            }
            msleep(30);
        }
        outcome=m_stopRequested.load()?"CANCEL":m_confirmed.load()?"CHECK_OK":"TIMEOUT";
    }
    if(!preview){
        record.finishedAtUtcMs=QDateTime::currentMSecsSinceEpoch();
        record.outcomeCode=outcome;
        record.note=QStringLiteral("信号检查 %1 点，%2").arg(n).arg(link.sourceLabel());
        storage::StorageError e;
        m_calibrationId=repo.insertCalibrationRecord(record,&e);
        if(m_calibrationId<1){
            view.state="ERROR";view.message=e.message;publish(view);m_active.store(false);return false;
        }
    }
    view.elapsedMs=0;
    view.windowSamples=analysisPoints;
    view.measuredHz=0;
    live.reset(view);
    view.qualityMessage.clear();view.heartRateStatus.clear();
    view.samplesReceived=0;
    view.recentPoints.clear();
    if(outcome=="CALIBRATE" && !m_stopRequested.load()){
        m_request.checkOnly=false;
        view.subjectAlias=m_request.subject.alias;
        view.durationSeconds=m_request.durationSeconds;
        view.gapsDetected=0;
        return true;
    }
    if(outcome=="CHECK_OK" && !m_stopRequested.load())return true;
    view.state=outcome=="CANCEL"?"STOPPED":"ERROR";
    if(!link.error.isEmpty())view.message=link.error;
    else if(outcome=="CANCEL")view.message=preview?"预览已结束，未保存测量数据。":"已取消校准，未创建正式会话。";
    else if(outcome=="TIMEOUT")view.message="校准或确认超时，请重新开始校准。";
    else if(outcome=="WEAK")view.message=QStringLiteral("幅度不足，峰峰值 %1 ADC，至少需要 %2 ADC。请调整探头后重试。").arg(hi-lo).arg(cfg.minSpan);
    else if(outcome=="CLIP")view.message="ADC 达到量程端点，请检查接线和探头位置。";
    else if(outcome=="TIMING")view.message="实测频率偏差超限，请检查连接后重试。";
    else view.message="采样中断或超时，请检查端口与供电后重试。";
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
        view.resetReason.clear();
        view.collected=view.detectedBeats=0;
        view.adcMin=view.adcMax=-1;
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
    const QString mode = QStringLiteral("LIVE");
    view.configSnapshotId=storedSnapshot->id;
    view.configVersionNo=storedSnapshot->versionNo;
    view.windowSamples=(loadedConfig.hrWindowMs*loadedConfig.samplingRateHz+500)/1000;
    std::unique_ptr<DataSource> source;
    {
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
        if(!checkHardware(*link,view,repo,loadedConfig)) return;
        // 从实时预览转入正式校准时沿用同一个串口句柄。
        if(view.state=="PREVIEW" && !checkHardware(*link,view,repo,loadedConfig)) return;
        if(m_stopRequested.load()){fail("已取消记录");return;}
        const auto subject=repo.subject(m_request.subject.id,&storageError);
        if(!subject || !subject->isActive){fail("请重新选择已启用的受测者。");return;}
        view.subjectAlias=subject->alias;
        source=std::move(link);
    }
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
    const qint64 startedAt = QDateTime::currentMSecsSinceEpoch();
    storage::Session session;
    session.subjectId = m_request.subject.id;
    session.deviceId = m_request.device.id;
    session.origin = m_request.device.origin;
    session.inputMode = mode;
    session.configSnapshotId = storedSnapshot->id;
    session.algorithmVersion = QString::fromLatin1(kLiveAlgorithmVersion);
    session.appVersion = QStringLiteral("0.3.0");
    {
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

    QSqlQuery binding(database->connection());
    binding.prepare("INSERT INTO board_measurements(session_id,calibration_id,port) VALUES(?,?,?)");
    binding.addBindValue(sessionId);
    binding.addBindValue(m_calibrationId);
    binding.addBindValue(m_request.port);
    if(!binding.exec()){
        repo.finishSession(sessionId,"ABORTED",QDateTime::currentMSecsSinceEpoch(),nullptr);
        fail("无法关联校准记录，请检查本地数据库。");
        return;
    }
    QHash<QString,qint64> lastEvent;
    auto recordEvent=[&](const QString &type,const QString &detail){
        const auto now=QDateTime::currentMSecsSinceEpoch();
        const auto key=type+detail;
        if(now-lastEvent.value(key)<10000)return;
        lastEvent.insert(key,now);
        QSqlQuery q(database->connection());
        q.prepare("INSERT INTO board_events(session_id,stamp,category,detail) VALUES(?,?,?,?)");
        q.addBindValue(sessionId);q.addBindValue(now);q.addBindValue(type);q.addBindValue(detail);
        view.alertNotice=q.exec()?detail:QStringLiteral("设备事件保存失败");
    };

    ProcessingContext context;
    context.configSnapshotId = storedSnapshot->id;
    context.configVersionNo = storedSnapshot->versionNo;
    context.config = loadedConfig;
    context.liveChecks = true;
    QString processorError;
    std::optional<SignalProcessor> processor = SignalProcessor::create(context, &processorError);
    if (!processor) {
        repo.finishSession(sessionId, QStringLiteral("ABORTED"),
                           QDateTime::currentMSecsSinceEpoch(), nullptr);
        fail(QStringLiteral("创建信号处理器失败：%1").arg(processorError));
        return;
    }

    view.inputMode=mode;
    view.scenario=source->sourceLabel();
    view.sessionId = sessionId;
    view.origin = session.origin;
    view.configVersionNo = storedSnapshot->versionNo;
    view.configSnapshotId = storedSnapshot->id;
    view.samplingRateHz = loadedConfig.samplingRateHz;
    view.ruleSummary = rule.enabled
        ? QStringLiteral("v%1 · < %2 / > %3 bpm · 持续 %4 ms · 冷却 %5 ms")
              .arg(rule.versionNo).arg(rule.lowerBpm, 0, 'f', 1).arg(rule.upperBpm, 0, 'f', 1)
              .arg(rule.minDurationMs).arg(rule.cooldownMs)
        : QStringLiteral("正在采集和处理数据，告警已关闭");
    view.message = view.deviceName;
    view.state = QStringLiteral("RUNNING");
    view.backlog = 0;
    view.pendingBatches = 0;
    publish(view);
    m_active.store(true);

    AlertEpisode alerts(rule);
    QHash<qint64, qint64> rawIds;
    QQueue<qint64> sequenceOrder;
    LiveAnalysis live;
    const int keep = loadedConfig.hrWindowMs*view.samplingRateHz/1000 + 4;
    QElapsedTimer clock;
    qint64 pausedMs=0, pauseAt=-1;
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
    QString lastReset;
    bool streamTimedOut = false;
    bool streamRecovering = false;
    QElapsedTimer sampleAge;
    sampleAge.start();
    constexpr qint64 kNoSampleTimeoutMs = 500;

    const auto activeMessage = [&]() {
        return view.deviceName;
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
            : QStringLiteral("采集已结束。心率结果按完整分析窗口计算。");
        view.backlog = 0;
        view.pendingBatches = 0;
        publish(view);
    };

    QObject::connect(source.get(), &DataSource::sourceError, source.get(),
                     [&](const QString &message) {
                         if (fatalError.isEmpty()) {
                             recordEvent("通信异常",message);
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
                             processor->noteGap(); alerts.resetEpisode(); live.reset(view);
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
                                 view.message = QStringLiteral("采集已恢复，正在收集新样本以重新计算心率。");
                             }
                         }
                         if (!batch.gaps.isEmpty()) {
                             view.recentPoints.clear();
                             live.reset(view);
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
                             row.deviceTimeRaw=sample.deviceUs;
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
                             gapRow.kind = QStringLiteral("SEQ_GAP");
                             gapRow.detail = QStringLiteral("实板序号不连续，已按缺失范围断开波形。");
                             storage::StorageError gapError;
                             if (repo.insertAcquisitionGap(gapRow, &gapError) < 0) {
                                 fatalError = QStringLiteral("采集缺口落库失败：%1").arg(gapError.message);
                                 return;
                             }
                             recordEvent("通信缺口",gapRow.detail);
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
                             const auto result=live.process(input,*processor,view,true);
                             if(result.resetWindow && result.quality.message!=lastReset)
                                 recordEvent("信号异常",result.quality.message);
                             if(view.measuredHz>0 && qAbs(view.measuredHz/view.samplingRateHz-1)>loadedConfig.rateTolerance/100.)
                                 recordEvent("采样异常",QStringLiteral("采样频率超出允许偏差"));
                             storage::ProcessedSample processed;
                             processed.rawSampleId = insertedRaw.at(i);
                             processed.filteredValue = result.filteredAdc;
                             processed.configSnapshotId = storedSnapshot->id;
                             processed.algorithmVersion = result.algorithmVersion;
                             processed.computedAtUtcMs = now;
                             filteredRows.append(processed);

                             const bool valid = result.heartRate.status == HeartRateStatus::Valid
                                 && result.heartRate.bpm && result.quality.acceptable();
                             const QString status = valid ? QStringLiteral("OK") : QStringLiteral("INVALID");
                             if(valid)++view.validSamples;
                             const QString firedKind = alerts.step(result);
                             const bool statusChanged = status != lastStoredStatus;
                             const bool persistResult = statusChanged || (++resultCounter % resultStride == 0)
                                 || !firedKind.isEmpty() || (result.resetWindow && lastReset!=result.quality.message);
                             lastReset=result.resetWindow ? result.quality.message : QString();
                             if (valid && streamRecovering) {
                                 streamRecovering=false;
                                 view.message=activeMessage();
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
                                 row.algorithmVersion = result.algorithmVersion;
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
            recordEvent("数据中断","连续 500 毫秒未收到采样数据");
            view.elapsedMs=elapsed();
            view.recentPoints.clear();
            live.reset(view);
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
    if(source->state()==SourceState::Error)source->stop();
    QObject::disconnect(source.get(), nullptr, nullptr, nullptr);
    const bool normal = fatalError.isEmpty() && (sourceFinished || timedOut);
    const QString terminal = !fatalError.isEmpty() ? QStringLiteral("ABORTED")
        : (normal ? QStringLiteral("COMPLETED") : QStringLiteral("INTERRUPTED"));
    QSqlQuery elapsedUpdate(database->connection());
    elapsedUpdate.prepare("UPDATE board_measurements SET active_ms=? WHERE session_id=?");
    elapsedUpdate.addBindValue(view.elapsedMs);
    elapsedUpdate.addBindValue(sessionId);
    if(!elapsedUpdate.exec())view.alertNotice="有效时长保存失败";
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
