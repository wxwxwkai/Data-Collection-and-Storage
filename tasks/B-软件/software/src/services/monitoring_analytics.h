#pragma once

#include "storage/storage_types.h"

#include <QString>
#include <QImage>
#include <QVector>

#include <optional>

namespace pulselab::storage {
class Database;
class StorageRepository;
}

namespace pulselab::services {

struct BoardSession {
    qint64 id=0, subjectId=0, deviceId=0, start=0, end=0, samples=0, missing=0, duration=0;
    QString alias, device, firmware, port, filter;
    int hz=0, total=0, valid=0;
    double average=0, low=0, high=0, quality=0;
};

struct BoardSample {
    qint64 time=0, sequence=0;
    double raw=0;
    std::optional<double> filtered;
};

QImage waveImage(const QVector<BoardSample> &points,qint64 from,qint64 to,qint64 marker=0);

struct BoardEvent {
    qint64 id=0, time=0;
    QString subject, category, detail;
    qint64 eventId=0,confirmed=0;
};

class HistoryService;
struct AlertListItem {
    storage::AlertWithAck record;
    qint64 subjectId=0,deviceId=0;
    QString subjectAlias;
    QString deviceName;
    QString origin;
    QString inputMode;
    QString suggestion;
};

/** Rules are append-only versions; facts already triggered never change. */
class AlertService final {
public:
    explicit AlertService(storage::Database &database);
    bool saveRule(double lowerBpm, double upperBpm, qint64 minDurationMs,
                  qint64 cooldownMs, bool enabled, const QString &note,
                  storage::AlertRule *saved, QString *error = nullptr);
    std::optional<storage::AlertRule> latestRule(QString *error = nullptr) const;
    QVector<AlertListItem> list(storage::AlertStatusFilter status,
                                qint64 fromUtcMs, qint64 toUtcMs,
                                const QString &origin = QString(),
                                qint64 sessionId = 0, QString *error = nullptr) const;
    bool acknowledge(qint64 alertId, const QString &acknowledgedBy,
                     const QString &note, qint64 atUtcMs, QString *error = nullptr);
    HistoryService history() const;
    bool confirmEvent(qint64 event,const QString &name);
    static QString localSuggestion(const AlertListItem &item);

private:
    storage::Database &m_database;
};

struct HistoryFilter {
    qint64 fromUtcMs = 0;
    qint64 toUtcMs = 0; // exclusive
    QString origin = QStringLiteral("REAL");
    qint64 subjectId = 0;
    qint64 deviceId = 0;
    qint64 sessionId = 0;
    qint64 bucketMs = 1000;
    int page = 1;
    int pageSize = 50;
};

struct HistoryPoint {
    qint64 bucketStartUtcMs = 0;
    double averageBpm = 0.0;
    double minimumBpm = 0.0;
    double maximumBpm = 0.0;
    double averageQuality = 0.0;
    int validCount = 0;
    int invalidCount = 0;
    int goodCount = 0;
    int fairCount = 0;
    int poorCount = 0;
    int gapCount = 0;
};

struct HistoryDetail {
    qint64 resultId = -1;
    qint64 sessionId = -1;
    QString subjectAlias;
    QString deviceName;
    QString origin;
    QString inputMode;
    qint64 computedAtUtcMs = 0;
    QString resultStatus;
    std::optional<double> heartRateBpm;
    std::optional<double> qualityScore;
    QString qualityGrade;
    QString qualityReason;
    QString resultReason;
    qint64 windowStartRawId = -1;
    qint64 windowEndRawId = -1;
    qint64 configSnapshotId = -1;
    QString algorithmVersion;
    QString deviceCode;
    int configVersionNo = 0;
    QString firmwareVersion;
    QString protocolVersion;
};

struct HistoryGap {
    qint64 gapId = -1;
    qint64 sessionId = -1;
    QString subjectAlias;
    QString deviceName;
    QString deviceCode;
    QString origin;
    QString inputMode;
    qint64 startedAtUtcMs = 0;
    std::optional<qint64> endedAtUtcMs;
    std::optional<qint64> afterSampleId;
    std::optional<qint64> missingFromSeq;
    std::optional<qint64> missingToSeq;
    QString kind;
    QString detail;
    qint64 configSnapshotId = -1;
    int configVersionNo = 0;
    QString algorithmVersion;
    QString firmwareVersion;
    QString protocolVersion;
};

struct HistorySummary {
    QVector<HistoryPoint> points;
    QVector<HistoryDetail> details;
    QVector<HistoryGap> gaps;
    int totalCount = 0;
    int validCount = 0;
    int invalidCount = 0;
    int gapCount = 0;
    double averageBpm = 0.0;
    double minimumBpm = 0.0;
    double maximumBpm = 0.0;
    double averageQuality = 0.0;
    int goodCount = 0;
    int fairCount = 0;
    int poorCount = 0;
    int recountTotal = 0;
    int recountValid = 0;
};

/** Parameterised SQLite queries over persisted raw/processed facts only. */
class HistoryService final {
public:
    explicit HistoryService(storage::Database &database);
    QVector<BoardSession> measurements(qint64 id=0,QString *error=nullptr) const;
    QVector<BoardSample> waveform(qint64 id,qint64 start,qint64 end,QString *error=nullptr) const;
    QVector<BoardEvent> events(qint64 from,qint64 to,QString *error=nullptr) const;
    bool validate(const HistoryFilter &filter, QString *error = nullptr) const;
    bool query(const HistoryFilter &filter, HistorySummary *result,
               QString *error = nullptr) const;
    bool rawWindow(const HistoryDetail &detail, QVector<storage::RawSample> *raw,
                   QVector<storage::ProcessedSample> *filtered,
                   QString *error = nullptr) const;
private:
    storage::Database &m_database;
};

/**
 * Native PDF (QPdfWriter + QPainter) and UTF-8 BOM CSV exports. Files are
 * written through QSaveFile, so a failed write never leaves a half report.
 */
class ReportService final {
public:
    explicit ReportService(storage::Database &database);
    HistoryService history() const {return HistoryService(m_database);}
    bool exportReport(const HistoryFilter &filter, const QString &format,
                      const QString &displayTimezoneId, const QString &exportDir,
                      const QString &operatorLabel, QString *savedPath = nullptr,
                      QString *error = nullptr);
private:
    storage::Database &m_database;
};

} // namespace pulselab::services
