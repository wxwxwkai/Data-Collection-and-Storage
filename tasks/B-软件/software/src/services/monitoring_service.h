#pragma once

#include "domain/acquisition_config.h"
#include "storage/storage_types.h"

#include <QMutex>
#include <QString>
#include <QThread>
#include <QVector>

#include <atomic>
#include <optional>

namespace pulselab::storage { class Database; class StorageRepository; }
namespace pulselab::datasource { class Esp32Source; }

namespace pulselab::services {

struct MonitorPoint {
    double rawAdc = 0.0;
    double filteredAdc = 0.0;
    bool heartRateValid = false;
    qint64 timeMs = 0;
};

// An immutable, value-copied view. The UI polls this with a timer; the worker
// never touches any QWidget and never blocks on painting.
struct MonitorSnapshot {
    QString state = QStringLiteral("IDLE");
    QString message;
    qint64 sessionId = -1;
    QString subjectAlias;
    QString deviceName;
    QString origin = QStringLiteral("REAL");
    QString inputMode = QStringLiteral("LIVE");
    QString scenario;
    qint64 configVersionNo = 0;
    qint64 configSnapshotId = -1;
    qint64 ruleVersionNo = 0;
    QString ruleSummary;
    int samplingRateHz = 0;
    qint64 samplesReceived = 0;
    qint64 rawPersisted = 0;
    qint64 filteredPersisted = 0;
    qint64 resultsPersisted = 0;
    qint64 alertsTriggered = 0;
    qint64 gapsDetected = 0;
    qint64 elapsedMs = 0;
    int durationSeconds = 0;
    double measuredHz = 0;
    int windowSamples = 0;
    int collected = 0;
    int adcMin = -1;
    int adcMax = -1;
    int detectedBeats = 0;
    QString summary;
    qint64 validSamples = 0;
    int backlog = 0;
    int pendingBatches = 0;
    std::optional<double> heartRateBpm;
    std::optional<double> qualityScore;
    QString qualityGrade = QStringLiteral("UNKNOWN");
    QString heartRateStatus = QStringLiteral("CALCULATING");
    QString qualityMessage;
    QString resetReason;
    QString alertNotice;
    QVector<MonitorPoint> recentPoints;
};

struct MonitorRequest {
    storage::Subject subject;
    storage::Device device;
    qint64 configSnapshotId = -1;
    domain::AcquisitionConfig config;
    QString port;
    int durationSeconds = 0;
    bool checkOnly = false;
};

/**
 * 工作线程独占串口、算法和数据库连接，界面只读取有界快照。
 */
class MonitoringService final : public QThread {
public:
    explicit MonitoringService(storage::Database &database, QObject *parent = nullptr);
    ~MonitoringService() override;

    bool startMonitoring(const MonitorRequest &request, QString *error = nullptr);
    bool beginCalibration(const storage::Subject &subject, int durationSeconds);
    void confirmSignal() { m_confirmed.store(true); }
    void requestPause();
    void requestResume();
    void requestStop();
    void resetAfterLogout();
    bool monitoringActive() const { return m_active.load(); }
    MonitorSnapshot snapshot() const;

protected:
    void run() override;

private:
    // 界面提交请求，采集线程在预览循环退出后接管。
    std::optional<storage::Subject> m_pendingSubject;
    int m_pendingDuration = 0;
    qint64 m_calibrationId = -1;
    std::atomic<bool> m_confirmed{false};
    bool checkHardware(datasource::Esp32Source &,MonitorSnapshot &,storage::StorageRepository &,const domain::AcquisitionConfig &);
    void publish(const MonitorSnapshot &snapshot);
    storage::Database &m_database;
    MonitorRequest m_request;
    mutable QMutex m_snapshotMutex;
    MonitorSnapshot m_snapshot;
    std::atomic<bool> m_pauseRequested{false};
    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_active{false};
};

} // namespace pulselab::services
