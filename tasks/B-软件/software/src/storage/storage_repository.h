#pragma once

#include "storage/database.h"
#include "storage/storage_types.h"

#include <QVector>

namespace pulselab::storage {

/**
 * Parameterized repository for local teaching data.
 *
 * Error convention: every call clears `error` first. A failed call sets
 * error->code to DB_CONSTRAINT for CHECK/FK/UNIQUE/trigger rejections or to a
 * more specific code where noted. Read methods return nullopt / an empty list
 * on error. Single-row writes and batches are explicit BEGIN IMMEDIATE
 * transactions; batches and acknowledgements roll back as a unit on failure.
 * Raw samples, processed samples/results, alerts and acknowledgements are
 * append-only facts; the schema enforces that independently of this class.
 */
class StorageRepository {
public:
    explicit StorageRepository(Database &database);

    qint64 insertSubject(const Subject &subject, StorageError *error = nullptr);
    std::optional<Subject> subject(qint64 id, StorageError *error = nullptr) const;
    QVector<Subject> subjects(StorageError *error = nullptr) const;
    bool updateSubjectAlias(qint64 id, const QString &alias, qint64 updatedAtUtcMs,
                            StorageError *error = nullptr);
    bool setSubjectActive(qint64 id, bool active, qint64 updatedAtUtcMs,
                          StorageError *error = nullptr);

    qint64 insertDevice(const Device &device, StorageError *error = nullptr);
    std::optional<Device> device(qint64 id, StorageError *error = nullptr) const;
    QVector<Device> devices(StorageError *error = nullptr) const;
    bool updateDeviceDisplayName(qint64 id, const QString &displayName,
                                 qint64 updatedAtUtcMs, StorageError *error = nullptr);
    bool setDeviceActive(qint64 id, bool active, qint64 updatedAtUtcMs,
                         StorageError *error = nullptr);

    qint64 insertConfigSnapshot(const ConfigSnapshot &snapshot, StorageError *error = nullptr);
    /**
     * Atomically appends the snapshot after the current highest version.
     * `snapshot.versionNo` is ignored; the assigned version is written through
     * `assignedVersionNo` after a successful commit.
     */
    qint64 insertNextConfigSnapshot(const ConfigSnapshot &snapshot,
                                    qint64 *assignedVersionNo = nullptr,
                                    StorageError *error = nullptr);
    std::optional<ConfigSnapshot> configSnapshot(qint64 id, StorageError *error = nullptr) const;
    std::optional<ConfigSnapshot> latestConfigSnapshot(StorageError *error = nullptr) const;

    qint64 insertAlertRule(const AlertRule &rule, StorageError *error = nullptr);
    std::optional<AlertRule> alertRule(qint64 id, StorageError *error = nullptr) const;
    std::optional<AlertRule> latestAlertRule(StorageError *error = nullptr) const;

    qint64 insertSession(const Session &session, StorageError *error = nullptr);
    bool finishSession(qint64 id, const QString &terminalStatus,
                       std::optional<qint64> endedAtUtcMs,
                       StorageError *error = nullptr);
    std::optional<Session> session(qint64 id, StorageError *error = nullptr) const;

    /** Atomic ordered append. `sessionId` is authoritative for each bound row. */
    bool appendRawSamples(qint64 sessionId, const QVector<RawSample> &samples,
                          QVector<qint64> *insertedIds = nullptr,
                          StorageError *error = nullptr);
    /** Ordered by id; optional received-time range is [from, to). */
    QVector<RawSample> rawSamples(qint64 sessionId,
                                  std::optional<qint64> receivedFromUtcMs = std::nullopt,
                                  std::optional<qint64> receivedToUtcMs = std::nullopt,
                                  StorageError *error = nullptr) const;

    qint64 insertAcquisitionGap(const AcquisitionGap &gap, StorageError *error = nullptr);
    bool closeAcquisitionGap(qint64 gapId, qint64 endedAtUtcMs,
                             StorageError *error = nullptr);
    QVector<AcquisitionGap> acquisitionGaps(qint64 sessionId,
                                            StorageError *error = nullptr) const;

    bool appendProcessedSamples(qint64 sessionId, const QVector<ProcessedSample> &samples,
                                QVector<qint64> *insertedIds = nullptr,
                                StorageError *error = nullptr);
    QVector<ProcessedSample> processedSamples(qint64 sessionId,
                                              StorageError *error = nullptr) const;

    /** Atomic batch of metric windows. An INVALID result must carry no heart rate. */
    bool appendProcessedResults(qint64 sessionId, const QVector<ProcessedResult> &results,
                                QVector<qint64> *insertedIds = nullptr,
                                StorageError *error = nullptr);
    std::optional<ProcessedResult> processedResult(qint64 id,
                                                   StorageError *error = nullptr) const;
    /** Ordered by computed time then id; optional window is [from, to). */
    QVector<ProcessedResult> processedResults(qint64 sessionId,
                                              std::optional<qint64> computedFromUtcMs = std::nullopt,
                                              std::optional<qint64> computedToUtcMs = std::nullopt,
                                              StorageError *error = nullptr) const;

    qint64 insertAlert(const Alert &alert, StorageError *error = nullptr);
    std::optional<Alert> alert(qint64 id, StorageError *error = nullptr) const;
    /** Time range is half-open; results are ordered by triggered time then id. */
    QVector<AlertWithAck> alerts(const AlertQuery &filter = {},
                                 StorageError *error = nullptr) const;
    qint64 acknowledgeAlert(const AlertAck &acknowledgement, StorageError *error = nullptr);
    std::optional<AlertAck> alertAck(qint64 alertId, StorageError *error = nullptr) const;

    qint64 insertCalibrationRecord(const CalibrationRecord &record,
                                   StorageError *error = nullptr);
    QVector<CalibrationRecord> calibrationRecords(qint64 deviceId,
                                                  StorageError *error = nullptr) const;
    qint64 insertExportRecord(const ExportRecord &record, StorageError *error = nullptr);
    QVector<ExportRecord> exportRecords(StorageError *error = nullptr) const;

private:
    Database &m_database;
};

} // namespace pulselab::storage
