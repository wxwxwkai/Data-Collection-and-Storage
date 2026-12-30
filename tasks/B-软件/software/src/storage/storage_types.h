#pragma once

#include <QString>
#include <QVector>

#include <optional>

namespace pulselab::storage {

// Enum-like text columns use the exact uppercase values listed in each
// comment. They are validated again by SQLite CHECK constraints.

struct Subject {
    qint64 id = -1;
    QString alias;                 // trimmed, case-insensitive unique, 1..32 chars
    bool isActive = true;
    qint64 createdAtUtcMs = 0;
    qint64 updatedAtUtcMs = 0;
    bool accountOwned = false;     // auto-created personal profile; archive on account deletion
};

struct Device {
    qint64 id = -1;
    QString deviceCode;            // SIM-<suffix> for simulated; never use SIM- for real
    QString displayName;
    QString origin = QStringLiteral("SIMULATED"); // SIMULATED | REAL
    bool isActive = true;
    qint64 createdAtUtcMs = 0;
    qint64 updatedAtUtcMs = 0;
};

struct ConfigSnapshot {
    qint64 id = -1;
    qint64 versionNo = 0;
    qint64 createdAtUtcMs = 0;
    int samplingRateHz = 0;
    QString filterMethod;
    QString filterParamsJson = QStringLiteral("{}");
    qint64 hrWindowMs = 0;
    QString hrParamsJson = QStringLiteral("{}");
    QString note;                  // null when absent
};

struct AlertRule {
    qint64 id = -1;
    qint64 versionNo = 0;
    qint64 createdAtUtcMs = 0;
    double lowerBpm = 0.0;
    double upperBpm = 0.0;
    qint64 minDurationMs = 0;
    qint64 cooldownMs = 0;
    bool enabled = false;
    QString note;
};

struct Session {
    qint64 id = -1;
    qint64 subjectId = -1;
    qint64 deviceId = -1;
    QString origin = QStringLiteral("SIMULATED"); // SIMULATED | REAL
    QString inputMode = QStringLiteral("LIVE");   // LIVE | REPLAY
    qint64 configSnapshotId = -1;
    QString algorithmVersion;
    QString appVersion;
    QString protocolVersion;       // null when not documented / not applicable
    QString firmwareVersion;
    QString sourceRef;
    qint64 startedAtUtcMs = 0;
    std::optional<qint64> endedAtUtcMs;
    QString status = QStringLiteral("RUNNING");   // RUNNING | COMPLETED | ABORTED | INTERRUPTED
};

struct RawSample {
    qint64 id = -1;
    qint64 sessionId = -1;         // batch API's sessionId argument is authoritative on insert
    std::optional<qint64> sourceSeq; // required by DB for SIMULATED sessions
    std::optional<qint64> sampledAtUtcMs;
    std::optional<qint64> deviceTimeRaw;
    qint64 receivedAtUtcMs = 0;
    qint64 rawAdc = 0;             // unbounded device-code value, not millivolts
    QString deviceStatusRaw;       // null when absent
};

struct AcquisitionGap {
    qint64 id = -1;
    qint64 sessionId = -1;
    std::optional<qint64> afterSampleId;
    std::optional<qint64> missingFromSeq;
    std::optional<qint64> missingToSeq;
    qint64 startedAtUtcMs = 0;
    std::optional<qint64> endedAtUtcMs;
    QString kind = QStringLiteral("OTHER"); // SEQ_GAP TIME_GAP DISCONNECT REPLAY_MISSING PROCESSING_GAP OTHER
    QString detail;
};

struct ProcessedSample {
    qint64 id = -1;
    qint64 rawSampleId = -1;
    qint64 sessionId = -1;         // batch API's sessionId argument is authoritative on insert
    double filteredValue = 0.0;    // remains in the algorithm's numeric domain
    qint64 configSnapshotId = -1;
    QString algorithmVersion;
    qint64 computedAtUtcMs = 0;
};

struct ProcessedResult {
    qint64 id = -1;
    qint64 sessionId = -1;         // batch API's sessionId argument is authoritative on insert
    qint64 windowStartSampleId = -1;
    qint64 windowEndSampleId = -1;
    QString resultStatus = QStringLiteral("INVALID"); // OK | INVALID
    std::optional<double> heartRateBpm;
    std::optional<double> qualityScore;
    QString qualityGrade = QStringLiteral("INVALID"); // GOOD FAIR POOR INVALID
    QString qualityReason;
    QString resultReason;
    qint64 configSnapshotId = -1;
    QString algorithmVersion;
    qint64 computedAtUtcMs = 0;
};

struct Alert {
    qint64 id = -1;
    qint64 sessionId = -1;
    qint64 resultId = -1;
    qint64 ruleId = -1;
    qint64 ruleVersion = 0;
    QString alertKind = QStringLiteral("LOW_BPM"); // LOW_BPM | HIGH_BPM
    double thresholdBpm = 0.0;
    double measuredBpm = 0.0;
    QString qualityGrade = QStringLiteral("GOOD"); // GOOD | FAIR | POOR
    qint64 triggeredAtUtcMs = 0;
};

struct AlertAck {
    qint64 id = -1;
    qint64 alertId = -1;
    QString acknowledgedBy;
    qint64 acknowledgedAtUtcMs = 0;
    QString note;
};

struct AlertWithAck {
    Alert alert;
    std::optional<AlertAck> acknowledgement;
};

enum class AlertStatusFilter {
    Any,
    Unacknowledged,
    Acknowledged
};

struct AlertQuery {
    std::optional<qint64> sessionId;
    std::optional<qint64> fromUtcMs; // inclusive
    std::optional<qint64> toUtcMs;   // exclusive
    AlertStatusFilter status = AlertStatusFilter::Any;
};

struct CalibrationRecord {
    qint64 id = -1;
    qint64 deviceId = -1;
    QString operatorLabel;
    qint64 startedAtUtcMs = 0;
    std::optional<qint64> finishedAtUtcMs;
    QString outcomeCode;
    QString protocolVersion;
    QString firmwareVersion;
    QString parametersJson = QStringLiteral("{}");
    QString note;
};

struct ExportRecord {
    qint64 id = -1;
    qint64 createdAtUtcMs = 0;
    QString format = QStringLiteral("PDF"); // PDF | CSV
    QString status = QStringLiteral("SUCCESS"); // SUCCESS | FAILED
    QString timeBasis = QStringLiteral("RECEIVED"); // RECEIVED | SAMPLED
    qint64 timeStartUtcMs = 0;
    qint64 timeEndUtcMs = 0;       // half-open [start, end), end > start
    QString originFilter;          // null = all sources, otherwise SIMULATED / REAL
    QString filtersJson = QStringLiteral("{}");
    QString displayTimezoneId;
    QString outputDisplayName;
    QString failureReason;
};

} // namespace pulselab::storage
