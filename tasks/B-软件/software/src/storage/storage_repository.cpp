#include "storage/storage_repository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace pulselab::storage {

namespace {

void clearError(StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
}

void setQueryError(StorageError *error, const QSqlQuery &query, const QString &context)
{
    if (error) {
        *error = classifySqlError(query.lastError(), context);
    }
}

QVariant nullableText(const QString &value)
{
    return value.isNull() ? QVariant() : QVariant(value);
}

QVariant nullableInt(const std::optional<qint64> &value)
{
    return value.has_value() ? QVariant(*value) : QVariant();
}

QVariant nullableDouble(const std::optional<double> &value)
{
    return value.has_value() ? QVariant(*value) : QVariant();
}

std::optional<qint64> optionalInt(const QVariant &value)
{
    return value.isNull() ? std::nullopt : std::optional<qint64>(value.toLongLong());
}

std::optional<double> optionalDouble(const QVariant &value)
{
    return value.isNull() ? std::nullopt : std::optional<double>(value.toDouble());
}

QString optionalText(const QVariant &value)
{
    return value.isNull() ? QString() : value.toString();
}

bool prepareQuery(QSqlQuery &query, const QString &sql,
                  const QVector<QVariant> &values, StorageError *error,
                  const QString &context)
{
    if (!query.prepare(sql)) {
        setQueryError(error, query, context);
        return false;
    }
    for (const QVariant &value : values) {
        query.addBindValue(value);
    }
    return true;
}

qint64 insertWithoutTransaction(Database &database, const QString &sql,
                                const QVector<QVariant> &values, StorageError *error,
                                const QString &context)
{
    QSqlQuery query(database.connection());
    if (!prepareQuery(query, sql, values, error, context) || !query.exec()) {
        if (error && !error->isError()) {
            setQueryError(error, query, context);
        }
        return -1;
    }
    return query.lastInsertId().toLongLong();
}

qint64 insertOne(Database &database, const QString &sql, const QVector<QVariant> &values,
                 StorageError *error, const QString &context)
{
    clearError(error);
    if (!database.beginImmediate(error)) {
        return -1;
    }
    const qint64 id = insertWithoutTransaction(database, sql, values, error, context);
    if (id < 0) {
        database.rollback();
        return -1;
    }
    if (!database.commit(error)) {
        database.rollback();
        return -1;
    }
    return id;
}

bool updateOne(Database &database, const QString &sql, const QVector<QVariant> &values,
               StorageError *error, const QString &context, const QString &notFoundCode)
{
    clearError(error);
    if (!database.beginImmediate(error)) {
        return false;
    }
    bool ok = false;
    {
        QSqlQuery query(database.connection());
        if (!prepareQuery(query, sql, values, error, context)) {
            database.rollback();
            return false;
        }
        if (!query.exec()) {
            setQueryError(error, query, context);
            database.rollback();
            return false;
        }
        if (query.numRowsAffected() != 1) {
            setStorageError(error, notFoundCode,
                            context + QStringLiteral(": the target row does not exist."));
            database.rollback();
            return false;
        }
        ok = true;
    }
    if (!ok || !database.commit(error)) {
        database.rollback();
        return false;
    }
    return true;
}

Subject readSubject(const QSqlQuery &query)
{
    Subject value;
    value.id = query.value(0).toLongLong();
    value.alias = query.value(1).toString();
    value.isActive = query.value(2).toInt() != 0;
    value.createdAtUtcMs = query.value(3).toLongLong();
    value.updatedAtUtcMs = query.value(4).toLongLong();
    value.accountOwned = query.value(5).toInt() != 0;
    return value;
}

Device readDevice(const QSqlQuery &query)
{
    Device value;
    value.id = query.value(0).toLongLong();
    value.deviceCode = query.value(1).toString();
    value.displayName = query.value(2).toString();
    value.origin = query.value(3).toString();
    value.isActive = query.value(4).toInt() != 0;
    value.createdAtUtcMs = query.value(5).toLongLong();
    value.updatedAtUtcMs = query.value(6).toLongLong();
    return value;
}

ConfigSnapshot readConfigSnapshot(const QSqlQuery &query)
{
    ConfigSnapshot value;
    value.id = query.value(0).toLongLong();
    value.versionNo = query.value(1).toLongLong();
    value.createdAtUtcMs = query.value(2).toLongLong();
    value.samplingRateHz = query.value(3).toInt();
    value.filterMethod = query.value(4).toString();
    value.filterParamsJson = query.value(5).toString();
    value.hrWindowMs = query.value(6).toLongLong();
    value.hrParamsJson = query.value(7).toString();
    value.note = optionalText(query.value(8));
    return value;
}

AlertRule readAlertRule(const QSqlQuery &query)
{
    AlertRule value;
    value.id = query.value(0).toLongLong();
    value.versionNo = query.value(1).toLongLong();
    value.createdAtUtcMs = query.value(2).toLongLong();
    value.lowerBpm = query.value(3).toDouble();
    value.upperBpm = query.value(4).toDouble();
    value.minDurationMs = query.value(5).toLongLong();
    value.cooldownMs = query.value(6).toLongLong();
    value.enabled = query.value(7).toInt() != 0;
    value.note = optionalText(query.value(8));
    return value;
}

Session readSession(const QSqlQuery &query)
{
    Session value;
    value.id = query.value(0).toLongLong();
    value.subjectId = query.value(1).toLongLong();
    value.deviceId = query.value(2).toLongLong();
    value.origin = query.value(3).toString();
    value.inputMode = query.value(4).toString();
    value.configSnapshotId = query.value(5).toLongLong();
    value.algorithmVersion = query.value(6).toString();
    value.appVersion = query.value(7).toString();
    value.protocolVersion = optionalText(query.value(8));
    value.firmwareVersion = optionalText(query.value(9));
    value.sourceRef = optionalText(query.value(10));
    value.startedAtUtcMs = query.value(11).toLongLong();
    value.endedAtUtcMs = optionalInt(query.value(12));
    value.status = query.value(13).toString();
    return value;
}

ProcessedResult readProcessedResult(const QSqlQuery &query, int offset = 0)
{
    ProcessedResult value;
    value.id = query.value(offset + 0).toLongLong();
    value.sessionId = query.value(offset + 1).toLongLong();
    value.windowStartSampleId = query.value(offset + 2).toLongLong();
    value.windowEndSampleId = query.value(offset + 3).toLongLong();
    value.resultStatus = query.value(offset + 4).toString();
    value.heartRateBpm = optionalDouble(query.value(offset + 5));
    value.qualityScore = optionalDouble(query.value(offset + 6));
    value.qualityGrade = query.value(offset + 7).toString();
    value.qualityReason = optionalText(query.value(offset + 8));
    value.resultReason = optionalText(query.value(offset + 9));
    value.configSnapshotId = query.value(offset + 10).toLongLong();
    value.algorithmVersion = query.value(offset + 11).toString();
    value.computedAtUtcMs = query.value(offset + 12).toLongLong();
    return value;
}

Alert readAlert(const QSqlQuery &query, int offset = 0)
{
    Alert value;
    value.id = query.value(offset + 0).toLongLong();
    value.sessionId = query.value(offset + 1).toLongLong();
    value.resultId = query.value(offset + 2).toLongLong();
    value.ruleId = query.value(offset + 3).toLongLong();
    value.ruleVersion = query.value(offset + 4).toLongLong();
    value.alertKind = query.value(offset + 5).toString();
    value.thresholdBpm = query.value(offset + 6).toDouble();
    value.measuredBpm = query.value(offset + 7).toDouble();
    value.qualityGrade = query.value(offset + 8).toString();
    value.triggeredAtUtcMs = query.value(offset + 9).toLongLong();
    return value;
}

AlertAck readAlertAck(const QSqlQuery &query, int offset = 0)
{
    AlertAck value;
    value.id = query.value(offset + 0).toLongLong();
    value.alertId = query.value(offset + 1).toLongLong();
    value.acknowledgedBy = query.value(offset + 2).toString();
    value.acknowledgedAtUtcMs = query.value(offset + 3).toLongLong();
    value.note = optionalText(query.value(offset + 4));
    return value;
}

const QString kProcessedResultColumns = QStringLiteral(
    "r.id, r.session_id, r.window_start_sample_id, r.window_end_sample_id, "
    "r.result_status, r.heart_rate_bpm, r.quality_score, r.quality_grade, "
    "r.quality_reason, r.result_reason, r.config_snapshot_id, r.algorithm_version, "
    "r.computed_at_utc_ms");

} // namespace

StorageRepository::StorageRepository(Database &database)
    : m_database(database)
{
}

// ---------------------------------------------------------------- subjects --

qint64 StorageRepository::insertSubject(const Subject &subject, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO subjects(alias, is_active, created_at_utc_ms, updated_at_utc_ms, account_owned) VALUES(?, ?, ?, ?, ?)"),
        {subject.alias, subject.isActive ? 1 : 0, subject.createdAtUtcMs, subject.updatedAtUtcMs,
         subject.accountOwned ? 1 : 0},
        error, QStringLiteral("insert subject"));
}

std::optional<Subject> StorageRepository::subject(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, alias, is_active, created_at_utc_ms, updated_at_utc_ms, account_owned FROM visible_subjects WHERE id = ?"),
            {id}, error, QStringLiteral("find subject"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find subject"));
        return std::nullopt;
    }
    return query.next() ? std::optional<Subject>(readSubject(query)) : std::nullopt;
}

QVector<Subject> StorageRepository::subjects(StorageError *error) const
{
    clearError(error);
    QVector<Subject> rows;
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, alias, is_active, created_at_utc_ms, updated_at_utc_ms, account_owned FROM visible_subjects ORDER BY id"),
            {}, error, QStringLiteral("list subjects"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list subjects"));
        return rows;
    }
    while (query.next()) {
        rows.append(readSubject(query));
    }
    return rows;
}

bool StorageRepository::updateSubjectAlias(qint64 id, const QString &alias,
                                           qint64 updatedAtUtcMs, StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE subjects SET alias = ?, updated_at_utc_ms = ? WHERE id = ?"),
        {alias, updatedAtUtcMs, id}, error, QStringLiteral("rename subject"),
        QStringLiteral("SUBJECT_NOT_FOUND"));
}

bool StorageRepository::setSubjectActive(qint64 id, bool active, qint64 updatedAtUtcMs,
                                         StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE subjects SET is_active = ?, updated_at_utc_ms = ? WHERE id = ?"),
        {active ? 1 : 0, updatedAtUtcMs, id}, error, QStringLiteral("update subject"),
        QStringLiteral("SUBJECT_NOT_FOUND"));
}

// ----------------------------------------------------------------- devices --

qint64 StorageRepository::insertDevice(const Device &device, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO devices(device_code, display_name, origin, is_active, created_at_utc_ms, updated_at_utc_ms) VALUES(?, ?, ?, ?, ?, ?)"),
        {device.deviceCode, device.displayName, device.origin, device.isActive ? 1 : 0,
         device.createdAtUtcMs, device.updatedAtUtcMs},
        error, QStringLiteral("insert device"));
}

std::optional<Device> StorageRepository::device(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, device_code, display_name, origin, is_active, created_at_utc_ms, updated_at_utc_ms FROM devices WHERE id = ?"),
            {id}, error, QStringLiteral("find device"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find device"));
        return std::nullopt;
    }
    return query.next() ? std::optional<Device>(readDevice(query)) : std::nullopt;
}

QVector<Device> StorageRepository::devices(StorageError *error) const
{
    clearError(error);
    QVector<Device> rows;
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, device_code, display_name, origin, is_active, created_at_utc_ms, updated_at_utc_ms FROM devices ORDER BY id"),
            {}, error, QStringLiteral("list devices"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list devices"));
        return rows;
    }
    while (query.next()) {
        rows.append(readDevice(query));
    }
    return rows;
}

bool StorageRepository::updateDeviceDisplayName(qint64 id, const QString &displayName,
                                                qint64 updatedAtUtcMs, StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE devices SET display_name = ?, updated_at_utc_ms = ? WHERE id = ?"),
        {displayName, updatedAtUtcMs, id}, error, QStringLiteral("rename device"),
        QStringLiteral("DEVICE_NOT_FOUND"));
}

bool StorageRepository::setDeviceActive(qint64 id, bool active, qint64 updatedAtUtcMs,
                                        StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE devices SET is_active = ?, updated_at_utc_ms = ? WHERE id = ?"),
        {active ? 1 : 0, updatedAtUtcMs, id}, error, QStringLiteral("update device"),
        QStringLiteral("DEVICE_NOT_FOUND"));
}

// --------------------------------------------------------- config snapshots --

qint64 StorageRepository::insertConfigSnapshot(const ConfigSnapshot &snapshot, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO config_snapshots(version_no, created_at_utc_ms, sampling_rate_hz, filter_method, filter_params_json, hr_window_ms, hr_params_json, note) VALUES(?, ?, ?, ?, ?, ?, ?, ?)"),
        {snapshot.versionNo, snapshot.createdAtUtcMs, snapshot.samplingRateHz,
         snapshot.filterMethod, snapshot.filterParamsJson, snapshot.hrWindowMs,
         snapshot.hrParamsJson, nullableText(snapshot.note)},
        error, QStringLiteral("insert config snapshot"));
}

std::optional<ConfigSnapshot> StorageRepository::configSnapshot(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, version_no, created_at_utc_ms, sampling_rate_hz, filter_method, filter_params_json, hr_window_ms, hr_params_json, note FROM config_snapshots WHERE id = ?"),
            {id}, error, QStringLiteral("find config snapshot"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find config snapshot"));
        return std::nullopt;
    }
    return query.next() ? std::optional<ConfigSnapshot>(readConfigSnapshot(query)) : std::nullopt;
}

std::optional<ConfigSnapshot> StorageRepository::latestConfigSnapshot(StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!query.exec(QStringLiteral(
            "SELECT id, version_no, created_at_utc_ms, sampling_rate_hz, filter_method, filter_params_json, hr_window_ms, hr_params_json, note FROM config_snapshots ORDER BY version_no DESC LIMIT 1"))) {
        setQueryError(error, query, QStringLiteral("find latest config snapshot"));
        return std::nullopt;
    }
    return query.next() ? std::optional<ConfigSnapshot>(readConfigSnapshot(query)) : std::nullopt;
}

qint64 StorageRepository::insertNextConfigSnapshot(const ConfigSnapshot &snapshot,
                                                   qint64 *assignedVersionNo,
                                                   StorageError *error)
{
    clearError(error);
    if (assignedVersionNo) {
        *assignedVersionNo = 0;
    }
    if (!m_database.beginImmediate(error)) {
        return -1;
    }
    qint64 nextVersion = 0;
    {
        QSqlQuery query(m_database.connection());
        if (!query.exec(QStringLiteral(
                "SELECT COALESCE(MAX(version_no), 0) + 1 FROM config_snapshots"))
            || !query.next()) {
            setQueryError(error, query, QStringLiteral("allocate config snapshot version"));
            m_database.rollback();
            return -1;
        }
        nextVersion = query.value(0).toLongLong();
    }
    const qint64 id = insertWithoutTransaction(m_database,
        QStringLiteral("INSERT INTO config_snapshots(version_no, created_at_utc_ms, sampling_rate_hz, filter_method, filter_params_json, hr_window_ms, hr_params_json, note) VALUES(?, ?, ?, ?, ?, ?, ?, ?)"),
        {nextVersion, snapshot.createdAtUtcMs, snapshot.samplingRateHz,
         snapshot.filterMethod, snapshot.filterParamsJson, snapshot.hrWindowMs,
         snapshot.hrParamsJson, nullableText(snapshot.note)},
        error, QStringLiteral("insert config snapshot"));
    if (id < 0) {
        m_database.rollback();
        return -1;
    }
    if (!m_database.commit(error)) {
        m_database.rollback();
        return -1;
    }
    if (assignedVersionNo) {
        *assignedVersionNo = nextVersion;
    }
    return id;
}

// ------------------------------------------------------------- alert rules --

qint64 StorageRepository::insertAlertRule(const AlertRule &rule, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO alert_rules(version_no, created_at_utc_ms, lower_bpm, upper_bpm, min_duration_ms, cooldown_ms, enabled, note) VALUES(?, ?, ?, ?, ?, ?, ?, ?)"),
        {rule.versionNo, rule.createdAtUtcMs, rule.lowerBpm, rule.upperBpm,
         rule.minDurationMs, rule.cooldownMs, rule.enabled ? 1 : 0, nullableText(rule.note)},
        error, QStringLiteral("insert alert rule"));
}

std::optional<AlertRule> StorageRepository::alertRule(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, version_no, created_at_utc_ms, lower_bpm, upper_bpm, min_duration_ms, cooldown_ms, enabled, note FROM alert_rules WHERE id = ?"),
            {id}, error, QStringLiteral("find alert rule"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find alert rule"));
        return std::nullopt;
    }
    return query.next() ? std::optional<AlertRule>(readAlertRule(query)) : std::nullopt;
}

std::optional<AlertRule> StorageRepository::latestAlertRule(StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!query.exec(QStringLiteral(
            "SELECT id, version_no, created_at_utc_ms, lower_bpm, upper_bpm, min_duration_ms, cooldown_ms, enabled, note FROM alert_rules ORDER BY version_no DESC LIMIT 1"))) {
        setQueryError(error, query, QStringLiteral("find latest alert rule"));
        return std::nullopt;
    }
    return query.next() ? std::optional<AlertRule>(readAlertRule(query)) : std::nullopt;
}

// ---------------------------------------------------------------- sessions --

qint64 StorageRepository::insertSession(const Session &session, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO sessions(subject_id, device_id, origin, input_mode, config_snapshot_id, algorithm_version, app_version, protocol_version, firmware_version, source_ref, started_at_utc_ms, ended_at_utc_ms, status) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {session.subjectId, session.deviceId, session.origin, session.inputMode,
         session.configSnapshotId, session.algorithmVersion, session.appVersion,
         nullableText(session.protocolVersion), nullableText(session.firmwareVersion),
         nullableText(session.sourceRef), session.startedAtUtcMs,
         nullableInt(session.endedAtUtcMs), session.status},
        error, QStringLiteral("insert session"));
}

bool StorageRepository::finishSession(qint64 id, const QString &terminalStatus,
                                      std::optional<qint64> endedAtUtcMs,
                                      StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE sessions SET status = ?, ended_at_utc_ms = ? WHERE id = ?"),
        {terminalStatus, nullableInt(endedAtUtcMs), id}, error,
        QStringLiteral("finish session"), QStringLiteral("SESSION_NOT_FOUND"));
}

std::optional<Session> StorageRepository::session(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, subject_id, device_id, origin, input_mode, config_snapshot_id, algorithm_version, app_version, protocol_version, firmware_version, source_ref, started_at_utc_ms, ended_at_utc_ms, status FROM visible_sessions WHERE id = ?"),
            {id}, error, QStringLiteral("find session"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find session"));
        return std::nullopt;
    }
    return query.next() ? std::optional<Session>(readSession(query)) : std::nullopt;
}

// -------------------------------------------------------------- raw samples --

bool StorageRepository::appendRawSamples(qint64 sessionId, const QVector<RawSample> &samples,
                                         QVector<qint64> *insertedIds, StorageError *error)
{
    clearError(error);
    if (insertedIds) {
        insertedIds->clear();
    }
    if (samples.isEmpty()) {
        return true;
    }
    if (!m_database.beginImmediate(error)) {
        return false;
    }
    QVector<qint64> ids;
    ids.reserve(samples.size());
    {
        QSqlQuery query(m_database.connection());
        if (!query.prepare(QStringLiteral(
                "INSERT INTO raw_samples(session_id, source_seq, sampled_at_utc_ms, device_time_raw, received_at_utc_ms, raw_adc, device_status_raw) VALUES(?, ?, ?, ?, ?, ?, ?)"))) {
            setQueryError(error, query, QStringLiteral("prepare raw sample batch"));
            m_database.rollback();
            return false;
        }
        for (const RawSample &sample : samples) {
            query.bindValue(0, sessionId);
            query.bindValue(1, nullableInt(sample.sourceSeq));
            query.bindValue(2, nullableInt(sample.sampledAtUtcMs));
            query.bindValue(3, nullableInt(sample.deviceTimeRaw));
            query.bindValue(4, sample.receivedAtUtcMs);
            query.bindValue(5, sample.rawAdc);
            query.bindValue(6, nullableText(sample.deviceStatusRaw));
            if (!query.exec()) {
                setQueryError(error, query, QStringLiteral("insert raw sample batch"));
                m_database.rollback();
                return false;
            }
            ids.append(query.lastInsertId().toLongLong());
        }
    }
    if (!m_database.commit(error)) {
        m_database.rollback();
        return false;
    }
    if (insertedIds) {
        *insertedIds = ids;
    }
    return true;
}

QVector<RawSample> StorageRepository::rawSamples(qint64 sessionId,
                                                  std::optional<qint64> receivedFromUtcMs,
                                                  std::optional<qint64> receivedToUtcMs,
                                                  StorageError *error) const
{
    clearError(error);
    QString sql = QStringLiteral(
        "SELECT id, session_id, source_seq, sampled_at_utc_ms, device_time_raw, "
        "received_at_utc_ms, raw_adc, device_status_raw FROM raw_samples "
        "WHERE session_id = ? AND session_id IN (SELECT id FROM visible_sessions)");
    QVector<QVariant> binds{sessionId};
    if (receivedFromUtcMs) {
        sql += QStringLiteral(" AND received_at_utc_ms >= ?");
        binds.append(*receivedFromUtcMs);
    }
    if (receivedToUtcMs) {
        sql += QStringLiteral(" AND received_at_utc_ms < ?");
        binds.append(*receivedToUtcMs);
    }
    sql += QStringLiteral(" ORDER BY id");
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query, sql, binds, error, QStringLiteral("list raw samples")) || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list raw samples"));
        return {};
    }
    QVector<RawSample> rows;
    while (query.next()) {
        RawSample value;
        value.id = query.value(0).toLongLong();
        value.sessionId = query.value(1).toLongLong();
        value.sourceSeq = optionalInt(query.value(2));
        value.sampledAtUtcMs = optionalInt(query.value(3));
        value.deviceTimeRaw = optionalInt(query.value(4));
        value.receivedAtUtcMs = query.value(5).toLongLong();
        value.rawAdc = query.value(6).toLongLong();
        value.deviceStatusRaw = optionalText(query.value(7));
        rows.append(value);
    }
    return rows;
}

// --------------------------------------------------------- acquisition gaps --

qint64 StorageRepository::insertAcquisitionGap(const AcquisitionGap &gap, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO acquisition_gaps(session_id, after_sample_id, missing_from_seq, missing_to_seq, started_at_utc_ms, ended_at_utc_ms, kind, detail) VALUES(?, ?, ?, ?, ?, ?, ?, ?)"),
        {gap.sessionId, nullableInt(gap.afterSampleId), nullableInt(gap.missingFromSeq),
         nullableInt(gap.missingToSeq), gap.startedAtUtcMs, nullableInt(gap.endedAtUtcMs),
         gap.kind, nullableText(gap.detail)},
        error, QStringLiteral("insert acquisition gap"));
}

bool StorageRepository::closeAcquisitionGap(qint64 gapId, qint64 endedAtUtcMs,
                                             StorageError *error)
{
    return updateOne(m_database,
        QStringLiteral("UPDATE acquisition_gaps SET ended_at_utc_ms = ? WHERE id = ?"),
        {endedAtUtcMs, gapId}, error, QStringLiteral("close acquisition gap"),
        QStringLiteral("GAP_NOT_FOUND"));
}

QVector<AcquisitionGap> StorageRepository::acquisitionGaps(qint64 sessionId,
                                                            StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, session_id, after_sample_id, missing_from_seq, missing_to_seq, started_at_utc_ms, ended_at_utc_ms, kind, detail FROM acquisition_gaps WHERE session_id = ? AND session_id IN (SELECT id FROM visible_sessions) ORDER BY started_at_utc_ms, id"),
            {sessionId}, error, QStringLiteral("list acquisition gaps"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list acquisition gaps"));
        return {};
    }
    QVector<AcquisitionGap> rows;
    while (query.next()) {
        AcquisitionGap value;
        value.id = query.value(0).toLongLong();
        value.sessionId = query.value(1).toLongLong();
        value.afterSampleId = optionalInt(query.value(2));
        value.missingFromSeq = optionalInt(query.value(3));
        value.missingToSeq = optionalInt(query.value(4));
        value.startedAtUtcMs = query.value(5).toLongLong();
        value.endedAtUtcMs = optionalInt(query.value(6));
        value.kind = query.value(7).toString();
        value.detail = optionalText(query.value(8));
        rows.append(value);
    }
    return rows;
}

// -------------------------------------------------------- processed samples --

bool StorageRepository::appendProcessedSamples(qint64 sessionId,
                                                const QVector<ProcessedSample> &samples,
                                                QVector<qint64> *insertedIds,
                                                StorageError *error)
{
    clearError(error);
    if (insertedIds) {
        insertedIds->clear();
    }
    if (samples.isEmpty()) {
        return true;
    }
    if (!m_database.beginImmediate(error)) {
        return false;
    }
    QVector<qint64> ids;
    ids.reserve(samples.size());
    {
        QSqlQuery query(m_database.connection());
        if (!query.prepare(QStringLiteral(
                "INSERT INTO processed_samples(raw_sample_id, session_id, filtered_value, config_snapshot_id, algorithm_version, computed_at_utc_ms) VALUES(?, ?, ?, ?, ?, ?)"))) {
            setQueryError(error, query, QStringLiteral("prepare processed sample batch"));
            m_database.rollback();
            return false;
        }
        for (const ProcessedSample &sample : samples) {
            query.bindValue(0, sample.rawSampleId);
            query.bindValue(1, sessionId);
            query.bindValue(2, sample.filteredValue);
            query.bindValue(3, sample.configSnapshotId);
            query.bindValue(4, sample.algorithmVersion);
            query.bindValue(5, sample.computedAtUtcMs);
            if (!query.exec()) {
                setQueryError(error, query, QStringLiteral("insert processed sample batch"));
                m_database.rollback();
                return false;
            }
            ids.append(query.lastInsertId().toLongLong());
        }
    }
    if (!m_database.commit(error)) {
        m_database.rollback();
        return false;
    }
    if (insertedIds) {
        *insertedIds = ids;
    }
    return true;
}

QVector<ProcessedSample> StorageRepository::processedSamples(qint64 sessionId,
                                                              StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, raw_sample_id, session_id, filtered_value, config_snapshot_id, algorithm_version, computed_at_utc_ms FROM processed_samples WHERE session_id = ? AND session_id IN (SELECT id FROM visible_sessions) ORDER BY id"),
            {sessionId}, error, QStringLiteral("list processed samples"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list processed samples"));
        return {};
    }
    QVector<ProcessedSample> rows;
    while (query.next()) {
        ProcessedSample value;
        value.id = query.value(0).toLongLong();
        value.rawSampleId = query.value(1).toLongLong();
        value.sessionId = query.value(2).toLongLong();
        value.filteredValue = query.value(3).toDouble();
        value.configSnapshotId = query.value(4).toLongLong();
        value.algorithmVersion = query.value(5).toString();
        value.computedAtUtcMs = query.value(6).toLongLong();
        rows.append(value);
    }
    return rows;
}

// -------------------------------------------------------- processed results --

bool StorageRepository::appendProcessedResults(qint64 sessionId,
                                                const QVector<ProcessedResult> &results,
                                                QVector<qint64> *insertedIds,
                                                StorageError *error)
{
    clearError(error);
    if (insertedIds) {
        insertedIds->clear();
    }
    if (results.isEmpty()) {
        return true;
    }
    if (!m_database.beginImmediate(error)) {
        return false;
    }
    QVector<qint64> ids;
    ids.reserve(results.size());
    {
        QSqlQuery query(m_database.connection());
        if (!query.prepare(QStringLiteral(
                "INSERT INTO processed_results(session_id, window_start_sample_id, window_end_sample_id, result_status, heart_rate_bpm, quality_score, quality_grade, quality_reason, result_reason, config_snapshot_id, algorithm_version, computed_at_utc_ms) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"))) {
            setQueryError(error, query, QStringLiteral("prepare processed result batch"));
            m_database.rollback();
            return false;
        }
        for (const ProcessedResult &result : results) {
            query.bindValue(0, sessionId);
            query.bindValue(1, result.windowStartSampleId);
            query.bindValue(2, result.windowEndSampleId);
            query.bindValue(3, result.resultStatus);
            query.bindValue(4, nullableDouble(result.heartRateBpm));
            query.bindValue(5, nullableDouble(result.qualityScore));
            query.bindValue(6, result.qualityGrade);
            query.bindValue(7, nullableText(result.qualityReason));
            query.bindValue(8, nullableText(result.resultReason));
            query.bindValue(9, result.configSnapshotId);
            query.bindValue(10, result.algorithmVersion);
            query.bindValue(11, result.computedAtUtcMs);
            if (!query.exec()) {
                setQueryError(error, query, QStringLiteral("insert processed result batch"));
                m_database.rollback();
                return false;
            }
            ids.append(query.lastInsertId().toLongLong());
        }
    }
    if (!m_database.commit(error)) {
        m_database.rollback();
        return false;
    }
    if (insertedIds) {
        *insertedIds = ids;
    }
    return true;
}

std::optional<ProcessedResult> StorageRepository::processedResult(qint64 id,
                                                                  StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query, QStringLiteral("SELECT ") + kProcessedResultColumns
            + QStringLiteral(" FROM processed_results r WHERE r.session_id IN (SELECT id FROM visible_sessions) AND r.id = ?"),
            {id}, error, QStringLiteral("find processed result"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find processed result"));
        return std::nullopt;
    }
    return query.next() ? std::optional<ProcessedResult>(readProcessedResult(query)) : std::nullopt;
}

QVector<ProcessedResult> StorageRepository::processedResults(qint64 sessionId,
        std::optional<qint64> computedFromUtcMs, std::optional<qint64> computedToUtcMs,
        StorageError *error) const
{
    clearError(error);
    QString sql = QStringLiteral("SELECT ") + kProcessedResultColumns
        + QStringLiteral(" FROM processed_results r WHERE r.session_id IN (SELECT id FROM visible_sessions) AND r.session_id = ?");
    QVector<QVariant> binds{sessionId};
    if (computedFromUtcMs) {
        sql += QStringLiteral(" AND r.computed_at_utc_ms >= ?");
        binds.append(*computedFromUtcMs);
    }
    if (computedToUtcMs) {
        sql += QStringLiteral(" AND r.computed_at_utc_ms < ?");
        binds.append(*computedToUtcMs);
    }
    sql += QStringLiteral(" ORDER BY r.computed_at_utc_ms, r.id");
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query, sql, binds, error, QStringLiteral("list processed results"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list processed results"));
        return {};
    }
    QVector<ProcessedResult> rows;
    while (query.next()) {
        rows.append(readProcessedResult(query));
    }
    return rows;
}

// ------------------------------------------------------------------ alerts --

qint64 StorageRepository::insertAlert(const Alert &alert, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO alerts(session_id, result_id, rule_id, rule_version, alert_kind, threshold_bpm, measured_bpm, quality_grade, triggered_at_utc_ms) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {alert.sessionId, alert.resultId, alert.ruleId, alert.ruleVersion, alert.alertKind,
         alert.thresholdBpm, alert.measuredBpm, alert.qualityGrade, alert.triggeredAtUtcMs},
        error, QStringLiteral("insert alert"));
}

std::optional<Alert> StorageRepository::alert(qint64 id, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, session_id, result_id, rule_id, rule_version, alert_kind, threshold_bpm, measured_bpm, quality_grade, triggered_at_utc_ms FROM alerts WHERE id = ? AND session_id IN (SELECT id FROM visible_sessions)"),
            {id}, error, QStringLiteral("find alert"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find alert"));
        return std::nullopt;
    }
    return query.next() ? std::optional<Alert>(readAlert(query)) : std::nullopt;
}

QVector<AlertWithAck> StorageRepository::alerts(const AlertQuery &filter, StorageError *error) const
{
    clearError(error);
    QString sql = QStringLiteral(
        "SELECT a.id, a.session_id, a.result_id, a.rule_id, a.rule_version, a.alert_kind, "
        "a.threshold_bpm, a.measured_bpm, a.quality_grade, a.triggered_at_utc_ms, "
        "k.id, k.alert_id, k.acknowledged_by, k.acknowledged_at_utc_ms, k.note "
        "FROM alerts a JOIN visible_sessions vs ON vs.id=a.session_id LEFT JOIN alert_acks k ON k.alert_id = a.id WHERE 1 = 1");
    QVector<QVariant> binds;
    if (filter.fromUtcMs) {
        sql += QStringLiteral(" AND a.triggered_at_utc_ms >= ?");
        binds.append(*filter.fromUtcMs);
    }
    if (filter.toUtcMs) {
        sql += QStringLiteral(" AND a.triggered_at_utc_ms < ?");
        binds.append(*filter.toUtcMs);
    }
    if (filter.sessionId) {
        sql += QStringLiteral(" AND a.session_id = ?");
        binds.append(*filter.sessionId);
    }
    if (filter.status == AlertStatusFilter::Unacknowledged) {
        sql += QStringLiteral(" AND k.id IS NULL");
    } else if (filter.status == AlertStatusFilter::Acknowledged) {
        sql += QStringLiteral(" AND k.id IS NOT NULL");
    }
    sql += QStringLiteral(" ORDER BY a.triggered_at_utc_ms, a.id");
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query, sql, binds, error, QStringLiteral("list alerts")) || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list alerts"));
        return {};
    }
    QVector<AlertWithAck> rows;
    while (query.next()) {
        AlertWithAck row;
        row.alert = readAlert(query, 0);
        if (!query.value(10).isNull()) {
            row.acknowledgement = readAlertAck(query, 10);
        }
        rows.append(row);
    }
    return rows;
}

qint64 StorageRepository::acknowledgeAlert(const AlertAck &acknowledgement, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO alert_acks(alert_id, acknowledged_by, acknowledged_at_utc_ms, note) VALUES(?, ?, ?, ?)"),
        {acknowledgement.alertId, acknowledgement.acknowledgedBy,
         acknowledgement.acknowledgedAtUtcMs, nullableText(acknowledgement.note)},
        error, QStringLiteral("acknowledge alert"));
}

std::optional<AlertAck> StorageRepository::alertAck(qint64 alertId, StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, alert_id, acknowledged_by, acknowledged_at_utc_ms, note FROM alert_acks WHERE alert_id = ? AND alert_id IN (SELECT a.id FROM alerts a JOIN visible_sessions vs ON vs.id=a.session_id)"),
            {alertId}, error, QStringLiteral("find alert acknowledgement"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("find alert acknowledgement"));
        return std::nullopt;
    }
    return query.next() ? std::optional<AlertAck>(readAlertAck(query)) : std::nullopt;
}

// ---------------------------------------------------- calibration / exports --

qint64 StorageRepository::insertCalibrationRecord(const CalibrationRecord &record,
                                                   StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO calibration_records(device_id, operator_label, started_at_utc_ms, finished_at_utc_ms, outcome_code, protocol_version, firmware_version, parameters_json, note) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {record.deviceId, record.operatorLabel, record.startedAtUtcMs,
         nullableInt(record.finishedAtUtcMs), nullableText(record.outcomeCode),
         nullableText(record.protocolVersion), nullableText(record.firmwareVersion),
         record.parametersJson, nullableText(record.note)},
        error, QStringLiteral("insert calibration record"));
}

QVector<CalibrationRecord> StorageRepository::calibrationRecords(qint64 deviceId,
                                                                 StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!prepareQuery(query,
            QStringLiteral("SELECT id, device_id, operator_label, started_at_utc_ms, finished_at_utc_ms, outcome_code, protocol_version, firmware_version, parameters_json, note FROM calibration_records WHERE device_id = ? ORDER BY started_at_utc_ms, id"),
            {deviceId}, error, QStringLiteral("list calibration records"))
        || !query.exec()) {
        setQueryError(error, query, QStringLiteral("list calibration records"));
        return {};
    }
    QVector<CalibrationRecord> rows;
    while (query.next()) {
        CalibrationRecord value;
        value.id = query.value(0).toLongLong();
        value.deviceId = query.value(1).toLongLong();
        value.operatorLabel = query.value(2).toString();
        value.startedAtUtcMs = query.value(3).toLongLong();
        value.finishedAtUtcMs = optionalInt(query.value(4));
        value.outcomeCode = optionalText(query.value(5));
        value.protocolVersion = optionalText(query.value(6));
        value.firmwareVersion = optionalText(query.value(7));
        value.parametersJson = query.value(8).toString();
        value.note = optionalText(query.value(9));
        rows.append(value);
    }
    return rows;
}

qint64 StorageRepository::insertExportRecord(const ExportRecord &record, StorageError *error)
{
    return insertOne(m_database,
        QStringLiteral("INSERT INTO export_records(created_at_utc_ms, format, status, time_basis, time_start_utc_ms, time_end_utc_ms, origin_filter, filters_json, display_timezone_id, output_display_name, failure_reason) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {record.createdAtUtcMs, record.format, record.status, record.timeBasis,
         record.timeStartUtcMs, record.timeEndUtcMs, nullableText(record.originFilter),
         record.filtersJson, record.displayTimezoneId,
         nullableText(record.outputDisplayName), nullableText(record.failureReason)},
        error, QStringLiteral("insert export record"));
}

QVector<ExportRecord> StorageRepository::exportRecords(StorageError *error) const
{
    clearError(error);
    QSqlQuery query(m_database.connection());
    if (!query.exec(QStringLiteral(
            "SELECT id, created_at_utc_ms, format, status, time_basis, time_start_utc_ms, time_end_utc_ms, origin_filter, filters_json, display_timezone_id, output_display_name, failure_reason FROM export_records ORDER BY created_at_utc_ms DESC, id DESC"))) {
        setQueryError(error, query, QStringLiteral("list export records"));
        return {};
    }
    QVector<ExportRecord> rows;
    while (query.next()) {
        ExportRecord value;
        value.id = query.value(0).toLongLong();
        value.createdAtUtcMs = query.value(1).toLongLong();
        value.format = query.value(2).toString();
        value.status = query.value(3).toString();
        value.timeBasis = query.value(4).toString();
        value.timeStartUtcMs = query.value(5).toLongLong();
        value.timeEndUtcMs = query.value(6).toLongLong();
        value.originFilter = optionalText(query.value(7));
        value.filtersJson = query.value(8).toString();
        value.displayTimezoneId = query.value(9).toString();
        value.outputDisplayName = optionalText(query.value(10));
        value.failureReason = optionalText(query.value(11));
        rows.append(value);
    }
    return rows;
}

} // namespace pulselab::storage
