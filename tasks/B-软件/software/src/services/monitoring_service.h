#pragma once

#include "domain/acquisition_config.h"
#include "storage/storage_types.h"

#include <QMutex>
#include <QString>
#include <QThread>
#include <QVector>

#include <atomic>
#include <optional>

namespace pulselab::storage { class Database; }

namespace pulselab::services {

struct MonitorPoint {
    double rawAdc = 0.0;
    double filteredAdc = 0.0;
    bool heartRateValid = false;
};

// An immutable, value-copied view. The UI polls this with a timer; the worker
// never touches any QWidget and never blocks on painting.
struct MonitorSnapshot {
    QString state = QStringLiteral("IDLE");
    QString message;
    qint64 sessionId = -1;
    QString subjectAlias;
    QString deviceName;
    QString origin = QStringLiteral("SIMULATED");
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
    int backlog = 0;
    int pendingBatches = 0;
    std::optional<double> heartRateBpm;
    std::optional<double> qualityScore;
    QString qualityGrade = QStringLiteral("UNKNOWN");
    QString heartRateStatus = QStringLiteral("CALCULATING");
    QString qualityMessage;
    QString alertNotice;
    QVector<MonitorPoint> recentPoints;
};

struct MonitorRequest {
    storage::Subject subject;
    storage::Device device;
    qint64 configSnapshotId = -1;
    domain::AcquisitionConfig config;
    QString scenario = QStringLiteral("NORMAL_REST");
    quint32 seed = 20261225U;
    QString replayPath;
};

/**
 * Steps 07 native acquisition pipeline. A dedicated QThread owns the
 * simulated/replay source, reference SignalProcessor, its own SQLite
 * connection and all writes. The GUI only submits a start request and polls a
 * bounded snapshot. No serial port or network API is referenced.
 */
class MonitoringService final : public QThread {
public:
    explicit MonitoringService(storage::Database &database, QObject *parent = nullptr);
    ~MonitoringService() override;

    bool startMonitoring(const MonitorRequest &request, QString *error = nullptr);
    void requestPause();
    void requestResume();
    void requestStop();
    bool monitoringActive() const { return m_active.load(); }
    MonitorSnapshot snapshot() const;

protected:
    void run() override;

private:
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
