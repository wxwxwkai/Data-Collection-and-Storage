#include "services/monitoring_analytics.h"

#include "storage/database.h"
#include "storage/storage_repository.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>

namespace pulselab::services {

namespace {

void setError(QString *target, const QString &message)
{
    if (target) {
        *target = message;
    }
}

QString displayTime(qint64 utcMs, const QTimeZone &zone)
{
    return QDateTime::fromMSecsSinceEpoch(utcMs, zone).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss t"));
}

QString csvCell(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    if (value.contains(QLatin1Char(',')) || value.contains(QLatin1Char('"'))
        || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'))) {
        return QStringLiteral("\"%1\"").arg(value);
    }
    return value;
}

QString nullableNumber(const std::optional<double> &value, int precision = 1)
{
    return value ? QString::number(*value, 'f', precision) : QString();
}

QString bpmText(const storage::Alert &alert)
{
    return QStringLiteral("%1 bpm").arg(alert.measuredBpm, 0, 'f', 1);
}

} // namespace

// ------------------------------------------------------------- AlertService --

AlertService::AlertService(storage::Database &database) : m_database(database) {}

std::optional<storage::AlertRule> AlertService::latestRule(QString *error) const
{
    storage::StorageError storageError;
    storage::StorageRepository repository(m_database);
    const std::optional<storage::AlertRule> rule = repository.latestAlertRule(&storageError);
    if (!storageError.code.isEmpty()) {
        setError(error, storageError.message);
    }
    return rule;
}

bool AlertService::saveRule(double lowerBpm, double upperBpm, qint64 minDurationMs,
                            qint64 cooldownMs, bool enabled, const QString &note,
                            storage::AlertRule *saved, QString *error)
{
    if (!std::isfinite(lowerBpm) || !std::isfinite(upperBpm) || lowerBpm < 20.0
        || upperBpm > 250.0 || upperBpm - lowerBpm < 1.0) {
        setError(error, QStringLiteral("教学心率阈值需在 20–250 bpm 内，且上限必须大于下限。"));
        return false;
    }
    if (minDurationMs < 0 || minDurationMs > 600000 || cooldownMs < 0 || cooldownMs > 3600000) {
        setError(error, QStringLiteral("持续时间需为 0–600000 ms，冷却时间需为 0–3600000 ms。"));
        return false;
    }
    if (note.trimmed().size() > 120) {
        setError(error, QStringLiteral("规则备注最长 120 个字符。"));
        return false;
    }
    storage::StorageError storageError;
    storage::StorageRepository repository(m_database);
    const std::optional<storage::AlertRule> latest = repository.latestAlertRule(&storageError);
    if (!storageError.code.isEmpty()) {
        setError(error, storageError.message);
        return false;
    }
    storage::AlertRule rule;
    rule.versionNo = latest ? latest->versionNo + 1 : 1;
    rule.createdAtUtcMs = QDateTime::currentMSecsSinceEpoch();
    rule.lowerBpm = lowerBpm;
    rule.upperBpm = upperBpm;
    rule.minDurationMs = minDurationMs;
    rule.cooldownMs = cooldownMs;
    rule.enabled = enabled;
    rule.note = note.trimmed();
    rule.id = repository.insertAlertRule(rule, &storageError);
    if (rule.id < 0) {
        setError(error, QStringLiteral("无法保存规则版本：%1").arg(storageError.message));
        return false;
    }
    if (saved) {
        *saved = rule;
    }
    return true;
}

QString AlertService::localSuggestion(const AlertListItem &item)
{
    const storage::Alert &alert = item.record.alert;
    const QString direction = alert.alertKind == QStringLiteral("LOW_BPM")
        ? QStringLiteral("低于教学下限 %1 bpm").arg(alert.thresholdBpm, 0, 'f', 1)
        : QStringLiteral("高于教学上限 %1 bpm").arg(alert.thresholdBpm, 0, 'f', 1);
    return QStringLiteral("本次测得 %1，%2，质量等级 %3。建议先让受测者安静休息，"
                          "检查传感器贴合与手指温度，并复测确认；若多次出现或伴随不适，请及时告知教师。"
                          "本提示为本地规则生成的教学观察建议，不构成医疗诊断。")
        .arg(bpmText(alert), direction, alert.qualityGrade);
}

QVector<AlertListItem> AlertService::list(storage::AlertStatusFilter status,
                                          qint64 fromUtcMs, qint64 toUtcMs,
                                          const QString &origin, qint64 sessionId,
                                          QString *error) const
{
    auto fail = [&](const QString &message) {
        setError(error, message);
        return QVector<AlertListItem>{};
    };
    if (fromUtcMs < 0 || toUtcMs <= fromUtcMs) {
        return fail(QStringLiteral("查询时间范围无效：结束时间必须晚于开始时间。"));
    }
    storage::AlertQuery filter;
    filter.fromUtcMs = fromUtcMs;
    filter.toUtcMs = toUtcMs;
    filter.status = status;
    if (sessionId > 0) {
        filter.sessionId = sessionId;
    }
    storage::StorageError storageError;
    storage::StorageRepository repository(m_database);
    const QVector<storage::AlertWithAck> rows = repository.alerts(filter, &storageError);
    if (!storageError.code.isEmpty()) {
        return fail(storageError.message);
    }
    QSqlQuery meta(m_database.connection());
    if (!meta.prepare(QStringLiteral(
            "SELECT su.alias, d.display_name, s.origin, s.input_mode "
            "FROM sessions s JOIN subjects su ON su.id=s.subject_id "
            "JOIN devices d ON d.id=s.device_id WHERE s.id=?"))) {
        return fail(meta.lastError().text());
    }
    QVector<AlertListItem> out;
    for (const storage::AlertWithAck &record : rows) {
        AlertListItem item;
        item.record = record;
        meta.bindValue(0, record.alert.sessionId);
        if (!meta.exec() || !meta.next()) {
            return fail(QStringLiteral("告警关联的会话资料不存在。"));
        }
        item.subjectAlias = meta.value(0).toString();
        item.deviceName = meta.value(1).toString();
        item.origin = meta.value(2).toString();
        item.inputMode = meta.value(3).toString();
        meta.finish();
        if (!origin.isEmpty() && item.origin != origin) {
            continue;
        }
        item.suggestion = localSuggestion(item);
        out.append(item);
    }
    return out;
}

bool AlertService::acknowledge(qint64 alertId, const QString &acknowledgedBy,
                                const QString &note, qint64 atUtcMs, QString *error)
{
    const QString who = acknowledgedBy.trimmed();
    if (who.isEmpty() || who.size() > 64) {
        setError(error, QStringLiteral("确认人需为 1–64 个字符。"));
        return false;
    }
    if (note.trimmed().size() > 240) {
        setError(error, QStringLiteral("处理备注最长 240 个字符。"));
        return false;
    }
    storage::StorageError storageError;
    storage::StorageRepository repository(m_database);
    if (repository.alertAck(alertId, &storageError)) {
        setError(error, QStringLiteral("该告警已确认，无需重复处理。"));
        return false;
    }
    if (!storageError.code.isEmpty()) {
        setError(error, storageError.message);
        return false;
    }
    const std::optional<storage::Alert> alert = [&]() -> std::optional<storage::Alert> {
        const QVector<storage::AlertWithAck> found = repository.alerts({}, nullptr);
        for (const storage::AlertWithAck &candidate : found) {
            if (candidate.alert.id == alertId) {
                return candidate.alert;
            }
        }
        return std::nullopt;
    }();
    if (!alert) {
        setError(error, QStringLiteral("告警记录不存在。"));
        return false;
    }
    if (atUtcMs < alert->triggeredAtUtcMs) {
        setError(error, QStringLiteral("确认时间不能早于告警触发时间。"));
        return false;
    }
    storage::AlertAck ack;
    ack.alertId = alertId;
    ack.acknowledgedBy = who;
    ack.acknowledgedAtUtcMs = atUtcMs;
    ack.note = note.trimmed();
    if (repository.acknowledgeAlert(ack, &storageError) < 0) {
        setError(error, QStringLiteral("保存确认失败：%1").arg(storageError.message));
        return false;
    }
    return true;
}

// ----------------------------------------------------------- HistoryService --

HistoryService::HistoryService(storage::Database &database) : m_database(database) {}

bool HistoryService::validate(const HistoryFilter &filter, QString *error) const
{
    if (filter.fromUtcMs < 0 || filter.toUtcMs <= filter.fromUtcMs) {
        setError(error, QStringLiteral("查询时间范围无效：结束时间必须晚于开始时间。"));
        return false;
    }
    if (filter.origin != QStringLiteral("SIMULATED") && filter.origin != QStringLiteral("REAL")) {
        setError(error, QStringLiteral("请选择明确的来源（模拟或真实）；不同来源不混合统计。"));
        return false;
    }
    if (filter.bucketMs < 1000 || filter.bucketMs > 86400000) {
        setError(error, QStringLiteral("分桶宽度需在 1 秒到 24 小时之间。"));
        return false;
    }
    if (filter.toUtcMs - filter.fromUtcMs > 366LL * 86400000LL
        || (filter.toUtcMs - filter.fromUtcMs + filter.bucketMs - 1) / filter.bucketMs > 5000) {
        setError(error, QStringLiteral("时间范围或分桶数量过大，请缩小范围或增大分桶宽度。"));
        return false;
    }
    if (filter.page < 1 || filter.pageSize < 1 || filter.pageSize > 1000) {
        setError(error, QStringLiteral("分页参数无效。"));
        return false;
    }
    return true;
}

bool HistoryService::query(const HistoryFilter &filter, HistorySummary *result, QString *error) const
{
    if (result) {
        *result = HistorySummary{};
    }
    if (!result || !validate(filter, error)) {
        if (!result) {
            setError(error, QStringLiteral("缺少查询结果容器。"));
        }
        return false;
    }
    QSqlQuery query(m_database.connection());
    const QString where = QStringLiteral(
        " FROM processed_results pr JOIN sessions s ON s.id=pr.session_id "
        "JOIN subjects su ON su.id=s.subject_id JOIN devices d ON d.id=s.device_id "
        "LEFT JOIN config_snapshots cs ON cs.id=pr.config_snapshot_id "
        "WHERE pr.computed_at_utc_ms >= ? AND pr.computed_at_utc_ms < ? AND s.origin = ? "
        "AND (? = 0 OR s.subject_id = ?) AND (? = 0 OR s.device_id = ?) "
        "AND (? = 0 OR s.id = ?) ");
    auto bindFilters = [&](QSqlQuery &target) {
        target.addBindValue(filter.fromUtcMs);
        target.addBindValue(filter.toUtcMs);
        target.addBindValue(filter.origin);
        for (qint64 value : {filter.subjectId, filter.subjectId, filter.deviceId,
                             filter.deviceId, filter.sessionId, filter.sessionId}) {
            target.addBindValue(value);
        }
    };

    const QString sql = QStringLiteral(
        "SELECT (pr.computed_at_utc_ms / ?) * ? AS bucket, "
        "AVG(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END), "
        "MIN(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END), "
        "MAX(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END), "
        "AVG(pr.quality_score), COUNT(*), "
        "SUM(CASE WHEN pr.result_status='OK' THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN pr.result_status='INVALID' THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN pr.quality_grade='GOOD' THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN pr.quality_grade='FAIR' THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN pr.quality_grade='POOR' THEN 1 ELSE 0 END) ")
        + where + QStringLiteral("GROUP BY bucket ORDER BY bucket");
    if (!query.prepare(sql)) {
        setError(error, query.lastError().text());
        return false;
    }
    query.addBindValue(filter.bucketMs);
    query.addBindValue(filter.bucketMs);
    bindFilters(query);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        HistoryPoint point;
        point.bucketStartUtcMs = query.value(0).toLongLong();
        point.validCount = query.value(6).toInt();
        point.invalidCount = query.value(7).toInt();
        point.goodCount = query.value(8).toInt();
        point.fairCount = query.value(9).toInt();
        point.poorCount = query.value(10).toInt();
        if (point.validCount > 0) {
            point.averageBpm = query.value(1).toDouble();
            point.minimumBpm = query.value(2).toDouble();
            point.maximumBpm = query.value(3).toDouble();
        }
        point.averageQuality = query.value(4).isNull() ? 0.0 : query.value(4).toDouble();
        result->points.append(point);
        result->totalCount += point.validCount + point.invalidCount;
        result->validCount += point.validCount;
        result->invalidCount += point.invalidCount;
        result->goodCount += point.goodCount;
        result->fairCount += point.fairCount;
        result->poorCount += point.poorCount;
    }

    QSqlQuery recap(m_database.connection());
    if (!recap.prepare(QStringLiteral(
            "SELECT COUNT(*), COALESCE(SUM(CASE WHEN pr.result_status='OK' THEN 1 ELSE 0 END),0), "
            "COALESCE(AVG(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END),0), "
            "COALESCE(MIN(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END),0), "
            "COALESCE(MAX(CASE WHEN pr.result_status='OK' THEN pr.heart_rate_bpm END),0), "
            "COALESCE(AVG(pr.quality_score),0) ") + where)) {
        setError(error, recap.lastError().text());
        return false;
    }
    bindFilters(recap);
    if (!recap.exec() || !recap.next()) {
        setError(error, recap.lastError().text());
        return false;
    }
    result->recountTotal = recap.value(0).toInt();
    result->recountValid = recap.value(1).toInt();
    result->averageBpm = recap.value(2).toDouble();
    result->minimumBpm = recap.value(3).toDouble();
    result->maximumBpm = recap.value(4).toDouble();
    result->averageQuality = recap.value(5).toDouble();
    if (result->recountTotal != result->totalCount || result->recountValid != result->validCount) {
        setError(error, QStringLiteral("分桶统计与数据库复核不一致。"));
        return false;
    }

    QSqlQuery gaps(m_database.connection());
    if (!gaps.prepare(QStringLiteral(
            "SELECT g.id, g.session_id, su.alias, d.display_name, d.device_code, s.origin, "
            "s.input_mode, g.started_at_utc_ms, g.ended_at_utc_ms, g.after_sample_id, "
            "g.missing_from_seq, g.missing_to_seq, g.kind, g.detail, s.config_snapshot_id, cs.version_no, "
            "s.algorithm_version, s.firmware_version, s.protocol_version "
            "FROM acquisition_gaps g JOIN sessions s ON s.id=g.session_id "
            "JOIN subjects su ON su.id=s.subject_id JOIN devices d ON d.id=s.device_id "
            "LEFT JOIN config_snapshots cs ON cs.id=s.config_snapshot_id "
            "WHERE g.started_at_utc_ms >= ? AND g.started_at_utc_ms < ? AND s.origin=? "
            "AND (? = 0 OR s.subject_id = ?) AND (? = 0 OR s.device_id = ?) "
            "AND (? = 0 OR s.id = ?) ORDER BY g.started_at_utc_ms, g.id"))) {
        setError(error, gaps.lastError().text());
        return false;
    }
    gaps.addBindValue(filter.fromUtcMs);
    gaps.addBindValue(filter.toUtcMs);
    gaps.addBindValue(filter.origin);
    for (qint64 value : {filter.subjectId, filter.subjectId, filter.deviceId,
                         filter.deviceId, filter.sessionId, filter.sessionId}) {
        gaps.addBindValue(value);
    }
    if (!gaps.exec()) {
        setError(error, gaps.lastError().text());
        return false;
    }
    while (gaps.next()) {
        HistoryGap gap;
        gap.gapId = gaps.value(0).toLongLong();
        gap.sessionId = gaps.value(1).toLongLong();
        gap.subjectAlias = gaps.value(2).toString();
        gap.deviceName = gaps.value(3).toString();
        gap.deviceCode = gaps.value(4).toString();
        gap.origin = gaps.value(5).toString();
        gap.inputMode = gaps.value(6).toString();
        gap.startedAtUtcMs = gaps.value(7).toLongLong();
        if (!gaps.value(8).isNull()) gap.endedAtUtcMs = gaps.value(8).toLongLong();
        if (!gaps.value(9).isNull()) gap.afterSampleId = gaps.value(9).toLongLong();
        if (!gaps.value(10).isNull()) gap.missingFromSeq = gaps.value(10).toLongLong();
        if (!gaps.value(11).isNull()) gap.missingToSeq = gaps.value(11).toLongLong();
        gap.kind = gaps.value(12).toString();
        gap.detail = gaps.value(13).toString();
        gap.configSnapshotId = gaps.value(14).toLongLong();
        gap.configVersionNo = gaps.value(15).toInt();
        gap.algorithmVersion = gaps.value(16).toString();
        gap.firmwareVersion = gaps.value(17).toString();
        gap.protocolVersion = gaps.value(18).toString();
        result->gaps.append(gap);
    }
    result->gapCount = result->gaps.size();
    for (HistoryPoint &point : result->points) {
        QSqlQuery bucketGap(m_database.connection());
        bucketGap.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM acquisition_gaps g JOIN sessions s ON s.id=g.session_id "
            "WHERE s.origin=? AND (? = 0 OR s.subject_id = ?) AND (? = 0 OR s.device_id = ?) "
            "AND (? = 0 OR s.id = ?) AND g.started_at_utc_ms < ? "
            "AND COALESCE(g.ended_at_utc_ms, g.started_at_utc_ms + 1) >= ? "
            "AND g.started_at_utc_ms < ? AND COALESCE(g.ended_at_utc_ms, g.started_at_utc_ms + 1) >= ?"));
        bucketGap.addBindValue(filter.origin);
        for (qint64 value : {filter.subjectId, filter.subjectId, filter.deviceId,
                             filter.deviceId, filter.sessionId, filter.sessionId}) {
            bucketGap.addBindValue(value);
        }
        const qint64 bucketEnd = point.bucketStartUtcMs + filter.bucketMs;
        bucketGap.addBindValue(qMin(filter.toUtcMs, bucketEnd));
        bucketGap.addBindValue(qMax(filter.fromUtcMs, point.bucketStartUtcMs));
        bucketGap.addBindValue(qMin(filter.toUtcMs, bucketEnd));
        bucketGap.addBindValue(qMax(filter.fromUtcMs, point.bucketStartUtcMs));
        if (bucketGap.exec() && bucketGap.next()) {
            point.gapCount = bucketGap.value(0).toInt();
        }
    }

    QSqlQuery details(m_database.connection());
    const QString detailSql = QStringLiteral(
        "SELECT pr.id, pr.session_id, su.alias, d.display_name, s.origin, s.input_mode, "
        "pr.computed_at_utc_ms, pr.result_status, pr.heart_rate_bpm, pr.quality_score, "
        "pr.quality_grade, pr.quality_reason, pr.result_reason, pr.window_start_sample_id, "
        "pr.window_end_sample_id, pr.config_snapshot_id, pr.algorithm_version, "
        "d.device_code, cs.version_no, s.firmware_version, s.protocol_version ")
        + where + QStringLiteral("ORDER BY pr.computed_at_utc_ms DESC, pr.id DESC LIMIT ? OFFSET ?");
    if (!details.prepare(detailSql)) {
        setError(error, details.lastError().text());
        return false;
    }
    bindFilters(details);
    details.addBindValue(filter.pageSize);
    details.addBindValue((filter.page - 1) * filter.pageSize);
    if (!details.exec()) {
        setError(error, details.lastError().text());
        return false;
    }
    while (details.next()) {
        HistoryDetail item;
        item.resultId = details.value(0).toLongLong();
        item.sessionId = details.value(1).toLongLong();
        item.subjectAlias = details.value(2).toString();
        item.deviceName = details.value(3).toString();
        item.origin = details.value(4).toString();
        item.inputMode = details.value(5).toString();
        item.computedAtUtcMs = details.value(6).toLongLong();
        item.resultStatus = details.value(7).toString();
        if (!details.value(8).isNull()) {
            item.heartRateBpm = details.value(8).toDouble();
        }
        if (!details.value(9).isNull()) {
            item.qualityScore = details.value(9).toDouble();
        }
        item.qualityGrade = details.value(10).toString();
        item.qualityReason = details.value(11).toString();
        item.resultReason = details.value(12).toString();
        item.windowStartRawId = details.value(13).toLongLong();
        item.windowEndRawId = details.value(14).toLongLong();
        item.configSnapshotId = details.value(15).toLongLong();
        item.algorithmVersion = details.value(16).toString();
        item.deviceCode = details.value(17).toString();
        item.configVersionNo = details.value(18).toInt();
        item.firmwareVersion = details.value(19).toString();
        item.protocolVersion = details.value(20).toString();
        result->details.append(item);
    }
    return true;
}

bool HistoryService::rawWindow(const HistoryDetail &detail, QVector<storage::RawSample> *raw,
                               QVector<storage::ProcessedSample> *filtered,
                               QString *error) const
{
    if (!raw || !filtered) {
        setError(error, QStringLiteral("缺少原始明细容器。"));
        return false;
    }
    raw->clear();
    filtered->clear();
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "SELECT id, session_id, source_seq, sampled_at_utc_ms, device_time_raw, "
            "received_at_utc_ms, raw_adc, device_status_raw FROM raw_samples "
            "WHERE session_id=? AND id BETWEEN ? AND ? ORDER BY id"))) {
        setError(error, query.lastError().text());
        return false;
    }
    query.addBindValue(detail.sessionId);
    query.addBindValue(detail.windowStartRawId);
    query.addBindValue(detail.windowEndRawId);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        storage::RawSample row;
        row.id = query.value(0).toLongLong();
        row.sessionId = query.value(1).toLongLong();
        if (!query.value(2).isNull()) row.sourceSeq = query.value(2).toLongLong();
        if (!query.value(3).isNull()) row.sampledAtUtcMs = query.value(3).toLongLong();
        if (!query.value(4).isNull()) row.deviceTimeRaw = query.value(4).toLongLong();
        row.receivedAtUtcMs = query.value(5).toLongLong();
        row.rawAdc = query.value(6).toLongLong();
        row.deviceStatusRaw = query.value(7).toString();
        raw->append(row);
    }
    storage::StorageRepository repository(m_database);
    *filtered = repository.processedSamples(detail.sessionId);
    std::sort(filtered->begin(), filtered->end(), [](const storage::ProcessedSample &a,
                                                       const storage::ProcessedSample &b) {
        return a.rawSampleId < b.rawSampleId;
    });
    return true;
}

// ------------------------------------------------------------ ReportService --

ReportService::ReportService(storage::Database &database) : m_database(database) {}

bool ReportService::exportReport(const HistoryFilter &inputFilter, const QString &format,
                                 const QString &displayTimezoneId, const QString &exportDir,
                                 const QString &operatorLabel, QString *savedPath, QString *error)
{
    const QString suffix = format.trimmed().toUpper();
    if (suffix != QStringLiteral("PDF") && suffix != QStringLiteral("CSV")) {
        setError(error, QStringLiteral("仅支持 PDF 或 CSV 格式。"));
        return false;
    }
    const QTimeZone zone(displayTimezoneId.toUtf8());
    if (!zone.isValid()) {
        setError(error, QStringLiteral("显示时区无效，请使用 IANA 时区（如 Asia/Shanghai）。"));
        return false;
    }
    HistoryFilter filter = inputFilter;
    filter.page = 1;
    filter.pageSize = 100000; // max validation bound is 1000; report uses a larger bound below.
    if (filter.pageSize > 1000) {
        filter.pageSize = 1000;
    }
    HistoryService history(m_database);
    // Reports summarize the entire range even when the screen pages details.
    HistoryFilter validation = filter;
    validation.pageSize = 50;
    QString validationError;
    if (!history.validate(validation, &validationError)) {
        setError(error, validationError);
        return false;
    }
    HistorySummary summary;
    if (!history.query(filter, &summary, error)) {
        return false;
    }
    // For large result sets the report includes at most 1000 newest details;
    // summary numbers still come from the complete SQL aggregation.
    AlertService alertService(m_database);
    QString alertError;
    const QVector<AlertListItem> alerts = alertService.list(
        storage::AlertStatusFilter::Any, filter.fromUtcMs, filter.toUtcMs, filter.origin,
        filter.sessionId, &alertError);
    if (!alertError.isEmpty()) {
        setError(error, alertError);
        return false;
    }
    storage::StorageRepository repository(m_database);
    QDir directory(exportDir);
    if (!directory.exists() && !QDir().mkpath(exportDir)) {
        setError(error, QStringLiteral("无法创建导出目录。"));
        return false;
    }
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    const QString fileName = QStringLiteral("PulseLab_%1_%2_%3.%4")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")),
             filter.origin.toLower(), token, suffix.toLower());
    const QString path = directory.absoluteFilePath(fileName);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, QStringLiteral("无法创建导出文件：%1").arg(file.errorString()));
        return false;
    }
    bool written = false;
    QString writeError;
    if (suffix == QStringLiteral("PDF")) {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setResolution(96);
        writer.setTitle(QStringLiteral("脉迹 PulseLab 教学脉搏监测报告"));
        writer.setCreator(QStringLiteral("PulseLab native Qt report engine"));
        QPainter painter(&writer);
        if (!painter.isActive()) {
            writeError = QStringLiteral("无法初始化原生 PDF 绘制器。");
        } else {
            painter.setRenderHint(QPainter::Antialiasing, true);
            const int pageW = writer.width();
            const int pageH = writer.height();
            const QColor ink(QStringLiteral("#152D4E"));
            const QColor muted(QStringLiteral("#607B9E"));
            const QColor accent(QStringLiteral("#2E6BFF"));
            const QRect content(48, 44, pageW - 96, pageH - 88);
            painter.fillRect(QRect(0, 0, pageW, 16), accent);
            QFont title(QStringLiteral("Microsoft YaHei UI"));
            title.setPointSize(20);
            title.setBold(true);
            painter.setFont(title);
            painter.setPen(ink);
            painter.drawText(QRect(content.left(), content.top(), content.width(), 44),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("脉迹 PulseLab · 教学脉搏监测报告"));
            QFont body(QStringLiteral("Microsoft YaHei UI"));
            body.setPointSize(9);
            painter.setFont(body);
            painter.setPen(muted);
            painter.drawText(QRect(content.left(), content.top() + 44, content.width(), 38),
                             Qt::TextWordWrap,
                             QStringLiteral("教学观察记录，不作为医疗诊断依据。来源：%1 · 结果时间口径：computed_at_utc_ms 处理计算时间 · 时区：%2")
                                 .arg(filter.origin, zone.id()));
            int y = content.top() + 96;
            auto section = [&](const QString &heading) {
                painter.fillRect(QRect(content.left(), y, 4, 22), accent);
                QFont f = body;
                f.setPointSize(12);
                f.setBold(true);
                painter.setFont(f);
                painter.setPen(ink);
                painter.drawText(QRect(content.left() + 12, y, content.width() - 12, 24),
                                 Qt::AlignLeft | Qt::AlignVCenter, heading);
                painter.setFont(body);
                painter.setPen(muted);
                y += 30;
            };
            auto line = [&](const QString &text) {
                painter.setPen(ink);
                painter.drawText(QRect(content.left() + 12, y, content.width() - 24, 20),
                                 Qt::AlignLeft | Qt::AlignVCenter, text);
                y += 21;
            };
            auto subline = [&](const QString &text) {
                painter.setPen(muted);
                painter.drawText(QRect(content.left() + 24, y, content.width() - 48, 18),
                                 Qt::AlignLeft | Qt::AlignVCenter, text);
                y += 18;
            };
            section(QStringLiteral("01  报告范围与筛选条件"));
            line(QStringLiteral("开始（含）：%1    结束（不含）：%2")
                     .arg(displayTime(filter.fromUtcMs, zone), displayTime(filter.toUtcMs, zone)));
            line(QStringLiteral("来源：%1    分桶：%2 秒    受测者/设备/会话筛选：%3 / %4 / %5")
                     .arg(filter.origin).arg(filter.bucketMs / 1000)
                     .arg(filter.subjectId > 0 ? QString::number(filter.subjectId) : QStringLiteral("全部"))
                     .arg(filter.deviceId > 0 ? QString::number(filter.deviceId) : QStringLiteral("全部"))
                     .arg(filter.sessionId > 0 ? QString::number(filter.sessionId) : QStringLiteral("全部")));
            line(QStringLiteral("导出时间：%1    导出人：%2")
                     .arg(displayTime(QDateTime::currentMSecsSinceEpoch(), zone),
                          operatorLabel.trimmed().isEmpty() ? QStringLiteral("本机用户") : operatorLabel.trimmed()));
            line(QStringLiteral("时间字段：采集=sampled_at_utc_ms · 接收=received_at_utc_ms · 处理=computed_at_utc_ms。"));
            y += 6;
            section(QStringLiteral("02  趋势摘要"));
            if (summary.validCount == 0) {
                line(QStringLiteral("该范围内没有有效心率结果；未用 0 填补缺口或无效窗口。"));
            } else {
                line(QStringLiteral("有效结果 %1 条，平均 %2 bpm，最低 %3 bpm，最高 %4 bpm；平均质量分 %5。")
                         .arg(summary.validCount).arg(summary.averageBpm, 0, 'f', 1)
                         .arg(summary.minimumBpm, 0, 'f', 1).arg(summary.maximumBpm, 0, 'f', 1)
                         .arg(summary.averageQuality, 0, 'f', 1));
                line(QStringLiteral("质量分布：良好 %1 · 可接受 %2 · 较差 %3 · 无效 %4；采集缺口 %5 条。")
                         .arg(summary.goodCount).arg(summary.fairCount).arg(summary.poorCount)
                         .arg(summary.invalidCount).arg(summary.gapCount));
                // Native vector chart: connected only between adjacent buckets
                // that contain valid results and no reported acquisition gap.
                const QRect chart(content.left() + 12, y, content.width() - 24, 160);
                painter.setPen(QPen(QColor(QStringLiteral("#DDE8F4")), 1));
                painter.setBrush(QColor(QStringLiteral("#F7FAFE")));
                painter.drawRoundedRect(chart, 10, 10);
                const double upper = qMax(summary.maximumBpm + 8.0, summary.minimumBpm + 20.0);
                const double lower = qMin(summary.minimumBpm - 8.0, upper - 20.0);
                QVector<QPointF> polyline;
                auto flush = [&]() {
                    if (polyline.size() > 1) {
                        painter.setPen(QPen(accent, 2.4));
                        painter.drawPolyline(polyline.constData(), polyline.size());
                    }
                    if (polyline.size() == 1) {
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(accent);
                        painter.drawEllipse(polyline.first(), 3, 3);
                    }
                    polyline.clear();
                };
                qint64 previousBucket = -1;
                for (const HistoryPoint &point : summary.points) {
                    const bool continuous = point.validCount > 0 && point.gapCount == 0
                        && previousBucket >= 0
                        && point.bucketStartUtcMs == previousBucket + filter.bucketMs;
                    if (!continuous) {
                        flush();
                    }
                    if (point.validCount > 0) {
                        const double x = chart.left() + 16
                            + (chart.width() - 32) * double(point.bucketStartUtcMs - filter.fromUtcMs)
                                  / double(qMax<qint64>(1, filter.toUtcMs - filter.fromUtcMs));
                        const double yy = chart.bottom() - 16
                            - (chart.height() - 32) * (point.averageBpm - lower) / (upper - lower);
                        polyline.append(QPointF(x, yy));
                    }
                    previousBucket = point.bucketStartUtcMs;
                }
                flush();
                y += 174;
            }
            y += 8;
            section(QStringLiteral("03  采集缺口"));
            if (summary.gaps.isEmpty()) {
                line(QStringLiteral("所选范围内没有已持久化的采集缺口。"));
            } else {
                int shownGaps = 0;
                for (const HistoryGap &g : summary.gaps) {
                    if (shownGaps >= 8 || y > content.bottom() - 160) break;
                    const QString end = g.endedAtUtcMs ? displayTime(*g.endedAtUtcMs, zone)
                                                       : QStringLiteral("未提供（未闭合）");
                    const QString missing = g.missingFromSeq
                        ? (g.missingToSeq ? QStringLiteral("%1–%2").arg(*g.missingFromSeq).arg(*g.missingToSeq)
                                          : QString::number(*g.missingFromSeq))
                        : QStringLiteral("未提供");
                    const QString after = g.afterSampleId
                        ? QStringLiteral("#%1").arg(*g.afterSampleId) : QStringLiteral("未提供");
                    line(QStringLiteral("缺口 #%1 · %2 · 会话 #%3 · %4 / %5")
                             .arg(g.gapId).arg(g.kind).arg(g.sessionId).arg(g.subjectAlias, g.deviceName));
                    subline(QStringLiteral("开始 %1 → 结束 %2 · 缺少序号 %3 · 关联前样本 %4 · 说明：%5")
                                .arg(displayTime(g.startedAtUtcMs, zone), end, missing, after,
                                     g.detail.trimmed().isEmpty() ? QStringLiteral("未提供") : g.detail.trimmed()));
                    ++shownGaps;
                }
                if (shownGaps < summary.gaps.size()) {
                    line(QStringLiteral("PDF 仅展示前 %1 条缺口；全部 %2 条见 CSV 或历史页面。")
                             .arg(shownGaps).arg(summary.gaps.size()));
                }
            }
            y += 8;
            section(QStringLiteral("04  告警与人工确认"));
            if (alerts.isEmpty()) {
                line(QStringLiteral("范围内没有触发告警。"));
            } else {
                int shown = 0;
                for (const AlertListItem &item : alerts) {
                    if (shown++ >= 12 || y > content.bottom() - 180) break;
                    const storage::Alert &a = item.record.alert;
                    const QString kind = a.alertKind == QStringLiteral("LOW_BPM")
                        ? QStringLiteral("低心率") : QStringLiteral("高心率");
                    const QString state = item.record.acknowledgement
                        ? QStringLiteral("已确认（%1，%2）").arg(item.record.acknowledgement->acknowledgedBy,
                                displayTime(item.record.acknowledgement->acknowledgedAtUtcMs, zone))
                        : QStringLiteral("待确认");
                    line(QStringLiteral("#%1 %2 · %3 · 阈值 %4 · 实测 %5 · 规则 v%6 · %7")
                             .arg(a.id).arg(kind).arg(item.subjectAlias)
                             .arg(a.thresholdBpm, 0, 'f', 1).arg(a.measuredBpm, 0, 'f', 1)
                             .arg(a.ruleVersion).arg(state));
                }
                if (alerts.size() > 12) {
                    line(QStringLiteral("PDF 仅展示前 12 条；全部 %1 条见 CSV 或告警页面。").arg(alerts.size()));
                }
            }
            y += 8;
            section(QStringLiteral("05  结果明细（最新优先）"));
            int printed = 0;
            for (const HistoryDetail &d : summary.details) {
                if (y > content.bottom() - 260 || printed >= 14) break;
                const QString bpm = d.heartRateBpm
                    ? QStringLiteral("%1 bpm").arg(*d.heartRateBpm, 0, 'f', 1)
                    : QStringLiteral("无有效心率");
                line(QStringLiteral("%1 · #%2 · 会话 %3 · %4 · 质量 %5 · 快照 %6 · %7")
                         .arg(displayTime(d.computedAtUtcMs, zone)).arg(d.resultId).arg(d.sessionId)
                         .arg(bpm).arg(d.qualityGrade).arg(d.configSnapshotId).arg(d.resultStatus));
                painter.setPen(muted);
                painter.drawText(QRect(content.left() + 24, y, content.width() - 48, 18),
                                 Qt::AlignLeft | Qt::AlignVCenter,
                                 QStringLiteral("算法 %1 · 原始窗口 #%2..#%3").arg(d.algorithmVersion)
                                     .arg(d.windowStartRawId).arg(d.windowEndRawId));
                y += 19;
                ++printed;
            }
            if (printed == 0) {
                line(QStringLiteral("范围内没有已持久化的处理结果。"));
            }
            y += 8;
            section(QStringLiteral("06  版本与声明"));
            QVector<QStringList> versions;
            QStringList seenVersionKeys;
            auto collectVersion = [&](const QString &deviceCode, const QString &deviceName,
                                      const QString &firmware, const QString &protocol,
                                      const QString &algorithm, qint64 snapshotId, int versionNo) {
                const QString key = QStringList{deviceCode, firmware, protocol, algorithm,
                                                QString::number(snapshotId)}.join(QLatin1Char('|'));
                if (seenVersionKeys.contains(key)) return;
                seenVersionKeys.append(key);
                const QString firmwareText = firmware.trimmed().isEmpty()
                    ? QStringLiteral("未提供（模拟会话）") : firmware.trimmed();
                const QString protocolText = protocol.trimmed().isEmpty()
                    ? QStringLiteral("未提供（模拟会话）") : protocol.trimmed();
                const QString algorithmText = algorithm.trimmed().isEmpty()
                    ? QStringLiteral("未提供") : algorithm.trimmed();
                versions.append(QStringList{
                    QStringLiteral("设备 %1（%2） · 固件版本 %3 · 协议版本 %4")
                        .arg(deviceCode, deviceName, firmwareText, protocolText),
                    QStringLiteral("算法版本 %1 · 配置快照 #%2（版本 v%3）")
                        .arg(algorithmText).arg(snapshotId).arg(versionNo)});
            };
            for (const HistoryDetail &d : summary.details) {
                collectVersion(d.deviceCode, d.deviceName, d.firmwareVersion, d.protocolVersion,
                               d.algorithmVersion, d.configSnapshotId, d.configVersionNo);
            }
            for (const HistoryGap &g : summary.gaps) {
                collectVersion(g.deviceCode, g.deviceName, g.firmwareVersion, g.protocolVersion,
                               g.algorithmVersion, g.configSnapshotId, g.configVersionNo);
            }
            if (versions.isEmpty()) {
                line(QStringLiteral("所选范围内没有可关联的设备版本或算法版本记录。"));
            } else {
                int shownVersions = 0;
                for (const QStringList &versionLines : versions) {
                    if (shownVersions >= 4 || y > content.bottom() - 46) break;
                    for (const QString &text : versionLines) {
                        if (y > content.bottom() - 24) break;
                        line(text);
                    }
                    ++shownVersions;
                }
                if (shownVersions < versions.size()) {
                    line(QStringLiteral("其余 %1 组版本见 CSV 或数据字典。").arg(versions.size() - shownVersions));
                }
            }
            line(QStringLiteral("模拟来源不会伪装为真实测量；本报告不用于诊断、治疗或健康筛查。"));
            painter.end();
            written = true;
        }
    } else {
        constexpr int kColumnCount = 43;
        const QStringList header = {
            QStringLiteral("记录类型"), QStringLiteral("会话ID"), QStringLiteral("受测者代号"),
            QStringLiteral("设备名称"), QStringLiteral("来源"), QStringLiteral("输入模式"),
            QStringLiteral("时间(UTC ms)"), QStringLiteral("显示时间"),
            QStringLiteral("原始序号（GAP：起始序号）"), QStringLiteral("原始ADC（GAP：结束序号）"),
            QStringLiteral("滤波值"), QStringLiteral("结果状态"),
            QStringLiteral("心率bpm"), QStringLiteral("质量分"), QStringLiteral("质量等级"),
            QStringLiteral("质量说明"), QStringLiteral("告警编号"), QStringLiteral("告警类型"),
            QStringLiteral("阈值bpm"), QStringLiteral("规则版本"), QStringLiteral("确认人"),
            QStringLiteral("确认时间"), QStringLiteral("确认备注"), QStringLiteral("设备号"),
            QStringLiteral("采集时间(UTC ms)"), QStringLiteral("接收时间(UTC ms)"),
            QStringLiteral("处理时间(UTC ms)"), QStringLiteral("结果窗口起始样本ID"),
            QStringLiteral("结果窗口结束样本ID"), QStringLiteral("结果窗口起始序号"),
            QStringLiteral("结果窗口结束序号"), QStringLiteral("结果窗口起始采集时间(UTC ms)"),
            QStringLiteral("结果窗口结束采集时间(UTC ms)"), QStringLiteral("配置快照ID"),
            QStringLiteral("配置版本号"), QStringLiteral("算法版本"), QStringLiteral("固件版本"),
            QStringLiteral("协议版本"), QStringLiteral("会话状态"), QStringLiteral("缺口结束时间(UTC ms)"),
            QStringLiteral("缺口关联样本ID"), QStringLiteral("缺口类型"), QStringLiteral("缺口说明")
        };
        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        stream << QChar(0xFEFF);
        for (int i = 0; i < header.size(); ++i) {
            if (i > 0) stream << ',';
            stream << csvCell(header.at(i));
        }
        stream << "\r\n";
        const auto blankRow = [&]() {
            QStringList row;
            for (int i = 0; i < kColumnCount; ++i) row.append(QString());
            return row;
        };
        const auto emitRow = [&](QStringList cells) {
            for (QString &cell : cells) cell = csvCell(cell);
            stream << cells.join(',') << "\r\n";
        };
        const auto fillSessionTrace = [](QStringList &cells, const QSqlQuery &query, int first) {
            cells[33] = query.value(first).toString();
            cells[34] = query.value(first + 1).toString();
            cells[35] = query.value(first + 2).toString();
            cells[36] = query.value(first + 3).toString();
            cells[37] = query.value(first + 4).toString();
            cells[38] = query.value(first + 5).toString();
        };
        QSqlQuery q(m_database.connection());
        // Sample rows are selected by their persisted event time, as before.
        // The explicit time columns below distinguish acquisition, receipt and processing.
        q.prepare(QStringLiteral(
            "SELECT 'RAW', rs.session_id, su.alias, d.display_name, s.origin, s.input_mode, "
            "rs.received_at_utc_ms, rs.source_seq, rs.raw_adc, d.device_code, rs.sampled_at_utc_ms, "
            "rs.received_at_utc_ms, s.config_snapshot_id, cs.version_no, s.algorithm_version, "
            "s.firmware_version, s.protocol_version, s.status FROM raw_samples rs "
            "JOIN sessions s ON s.id=rs.session_id JOIN subjects su ON su.id=s.subject_id "
            "JOIN devices d ON d.id=s.device_id JOIN config_snapshots cs ON cs.id=s.config_snapshot_id "
            "WHERE rs.received_at_utc_ms>=? AND rs.received_at_utc_ms<? "
            "AND s.origin=? AND (?=0 OR s.subject_id=?) AND (?=0 OR s.device_id=?) AND (?=0 OR s.id=?) "
            "ORDER BY rs.received_at_utc_ms, rs.id"));
        q.addBindValue(filter.fromUtcMs); q.addBindValue(filter.toUtcMs); q.addBindValue(filter.origin);
        for (qint64 v : {filter.subjectId, filter.subjectId, filter.deviceId, filter.deviceId,
                         filter.sessionId, filter.sessionId}) q.addBindValue(v);
        if (q.exec()) {
            while (q.next()) {
                QStringList c = blankRow();
                for (int i = 0; i < 7; ++i) c[i] = q.value(i).toString();
                c[7] = displayTime(q.value(6).toLongLong(), zone);
                c[8] = q.value(7).toString();
                c[9] = q.value(8).toString();
                c[23] = q.value(9).toString();
                c[24] = q.value(10).toString();
                c[25] = q.value(11).toString();
                fillSessionTrace(c, q, 12);
                emitRow(c);
            }
        } else { writeError = q.lastError().text(); }
        if (writeError.isEmpty()) {
            q.prepare(QStringLiteral(
                "SELECT 'PROCESSED', ps.session_id, su.alias, d.display_name, s.origin, s.input_mode, "
                "ps.computed_at_utc_ms, rs.source_seq, rs.raw_adc, ps.filtered_value, d.device_code, "
                "rs.sampled_at_utc_ms, rs.received_at_utc_ms, ps.computed_at_utc_ms, ps.config_snapshot_id, "
                "cs.version_no, ps.algorithm_version, s.firmware_version, s.protocol_version, s.status "
                "FROM processed_samples ps JOIN raw_samples rs ON rs.id=ps.raw_sample_id "
                "JOIN sessions s ON s.id=ps.session_id JOIN subjects su ON su.id=s.subject_id "
                "JOIN devices d ON d.id=s.device_id JOIN config_snapshots cs ON cs.id=ps.config_snapshot_id "
                "WHERE ps.computed_at_utc_ms>=? AND ps.computed_at_utc_ms<? AND s.origin=? "
                "AND (?=0 OR s.subject_id=?) AND (?=0 OR s.device_id=?) AND (?=0 OR s.id=?) ORDER BY ps.id"));
            q.addBindValue(filter.fromUtcMs); q.addBindValue(filter.toUtcMs); q.addBindValue(filter.origin);
            for (qint64 v : {filter.subjectId, filter.subjectId, filter.deviceId, filter.deviceId,
                             filter.sessionId, filter.sessionId}) q.addBindValue(v);
            if (q.exec()) {
                while (q.next()) {
                    QStringList c = blankRow();
                    for (int i = 0; i < 7; ++i) c[i] = q.value(i).toString();
                    c[7] = displayTime(q.value(6).toLongLong(), zone);
                    c[8] = q.value(7).toString();
                    c[9] = q.value(8).toString();
                    c[10] = q.value(9).toString();
                    c[23] = q.value(10).toString();
                    c[24] = q.value(11).toString();
                    c[25] = q.value(12).toString();
                    c[26] = q.value(13).toString();
                    fillSessionTrace(c, q, 14);
                    emitRow(c);
                }
            } else { writeError = q.lastError().text(); }
        }
        if (writeError.isEmpty()) {
            q.prepare(QStringLiteral(
                "SELECT 'RESULT', pr.session_id, su.alias, d.display_name, s.origin, s.input_mode, "
                "pr.computed_at_utc_ms, pr.result_status, pr.heart_rate_bpm, pr.quality_score, "
                "pr.quality_grade, pr.result_reason, a.id, a.alert_kind, a.threshold_bpm, a.rule_version, "
                "ack.acknowledged_by, ack.acknowledged_at_utc_ms, ack.note, d.device_code, "
                "rw_start.sampled_at_utc_ms, rw_end.sampled_at_utc_ms, rw_start.received_at_utc_ms, "
                "rw_end.received_at_utc_ms, pr.computed_at_utc_ms, pr.window_start_sample_id, "
                "pr.window_end_sample_id, rw_start.source_seq, rw_end.source_seq, pr.config_snapshot_id, "
                "cs.version_no, pr.algorithm_version, s.firmware_version, s.protocol_version, s.status "
                "FROM processed_results pr JOIN sessions s ON s.id=pr.session_id "
                "JOIN subjects su ON su.id=s.subject_id JOIN devices d ON d.id=s.device_id "
                "JOIN raw_samples rw_start ON rw_start.id=pr.window_start_sample_id "
                "JOIN raw_samples rw_end ON rw_end.id=pr.window_end_sample_id "
                "JOIN config_snapshots cs ON cs.id=pr.config_snapshot_id "
                "LEFT JOIN alerts a ON a.result_id=pr.id LEFT JOIN alert_acks ack ON ack.alert_id=a.id "
                "WHERE pr.computed_at_utc_ms>=? AND pr.computed_at_utc_ms<? AND s.origin=? "
                "AND (?=0 OR s.subject_id=?) AND (?=0 OR s.device_id=?) AND (?=0 OR s.id=?) "
                "ORDER BY pr.computed_at_utc_ms, pr.id, a.id"));
            q.addBindValue(filter.fromUtcMs); q.addBindValue(filter.toUtcMs); q.addBindValue(filter.origin);
            for (qint64 v : {filter.subjectId, filter.subjectId, filter.deviceId, filter.deviceId,
                             filter.sessionId, filter.sessionId}) q.addBindValue(v);
            if (q.exec()) {
                while (q.next()) {
                    QStringList c = blankRow();
                    for (int i = 0; i < 7; ++i) c[i] = q.value(i).toString();
                    c[7] = displayTime(q.value(6).toLongLong(), zone);
                    c[11] = q.value(7).toString();
                    for (int i = 12; i <= 20; ++i) c[i] = q.value(i - 4).toString();
                    c[21] = q.value(17).isNull() ? QString() : displayTime(q.value(17).toLongLong(), zone);
                    c[22] = q.value(18).toString();
                    c[23] = q.value(19).toString();
                    // For a result, the primary acquisition/receipt time is the
                    // window's last raw sample; full window bounds follow below.
                    c[24] = q.value(21).toString();
                    c[25] = q.value(23).toString();
                    c[26] = q.value(24).toString();
                    c[27] = q.value(25).toString();
                    c[28] = q.value(26).toString();
                    c[29] = q.value(27).toString();
                    c[30] = q.value(28).toString();
                    c[31] = q.value(20).toString();
                    c[32] = q.value(21).toString();
                    c[33] = q.value(29).toString();
                    c[34] = q.value(30).toString();
                    c[35] = q.value(31).toString();
                    c[36] = q.value(32).toString();
                    c[37] = q.value(33).toString();
                    c[38] = q.value(34).toString();
                    emitRow(c);
                }
            } else { writeError = q.lastError().text(); }
        }
        if (writeError.isEmpty()) {
            q.prepare(QStringLiteral(
                "SELECT 'GAP', g.session_id, su.alias, d.display_name, s.origin, s.input_mode, "
                "g.started_at_utc_ms, g.missing_from_seq, g.missing_to_seq, g.ended_at_utc_ms, "
                "g.after_sample_id, g.kind, g.detail, d.device_code, s.config_snapshot_id, cs.version_no, "
                "s.algorithm_version, s.firmware_version, s.protocol_version, s.status FROM acquisition_gaps g "
                "JOIN sessions s ON s.id=g.session_id JOIN subjects su ON su.id=s.subject_id "
                "JOIN devices d ON d.id=s.device_id JOIN config_snapshots cs ON cs.id=s.config_snapshot_id "
                "WHERE g.started_at_utc_ms>=? AND g.started_at_utc_ms<? "
                "AND s.origin=? AND (?=0 OR s.subject_id=?) AND (?=0 OR s.device_id=?) AND (?=0 OR s.id=?) ORDER BY g.id"));
            q.addBindValue(filter.fromUtcMs); q.addBindValue(filter.toUtcMs); q.addBindValue(filter.origin);
            for (qint64 v : {filter.subjectId, filter.subjectId, filter.deviceId, filter.deviceId,
                             filter.sessionId, filter.sessionId}) q.addBindValue(v);
            if (q.exec()) {
                while (q.next()) {
                    QStringList c = blankRow();
                    for (int i = 0; i < 7; ++i) c[i] = q.value(i).toString();
                    c[7] = displayTime(q.value(6).toLongLong(), zone);
                    // Keep the old missing-sequence columns for compatibility;
                    // the record type itself is now the literal GAP, never its database id.
                    c[8] = q.value(7).toString();
                    c[9] = q.value(8).toString();
                    c[23] = q.value(13).toString();
                    c[39] = q.value(9).toString();
                    c[40] = q.value(10).toString();
                    c[41] = q.value(11).toString();
                    c[42] = q.value(12).toString();
                    fillSessionTrace(c, q, 14);
                    emitRow(c);
                }
            } else { writeError = q.lastError().text(); }
        }
        stream.flush();
        if (writeError.isEmpty() && stream.status() != QTextStream::Ok) {
            writeError = QStringLiteral("CSV 写入失败。");
        }
        written = writeError.isEmpty();
    }
    if (!written) {
        file.cancelWriting();
        setError(error, writeError.isEmpty() ? QStringLiteral("报告写入失败。") : writeError);
        storage::ExportRecord failure;
        failure.createdAtUtcMs = QDateTime::currentMSecsSinceEpoch();
        failure.format = suffix;
        failure.status = QStringLiteral("FAILED");
        failure.timeBasis = QStringLiteral("RECEIVED");
        failure.timeStartUtcMs = filter.fromUtcMs;
        failure.timeEndUtcMs = filter.toUtcMs;
        failure.originFilter = filter.origin;
        failure.filtersJson = QStringLiteral("{\"subjectId\":%1,\"deviceId\":%2,\"sessionId\":%3,\"bucketMs\":%4}")
            .arg(filter.subjectId).arg(filter.deviceId).arg(filter.sessionId).arg(filter.bucketMs);
        failure.displayTimezoneId = zone.id();
        failure.outputDisplayName = fileName;
        failure.failureReason = writeError;
        repository.insertExportRecord(failure, nullptr);
        return false;
    }
    if (!file.commit()) {
        setError(error, QStringLiteral("报告提交失败：%1").arg(file.errorString()));
        return false;
    }
    storage::ExportRecord record;
    record.createdAtUtcMs = QDateTime::currentMSecsSinceEpoch();
    record.format = suffix;
    record.status = QStringLiteral("SUCCESS");
    record.timeBasis = QStringLiteral("RECEIVED");
    record.timeStartUtcMs = filter.fromUtcMs;
    record.timeEndUtcMs = filter.toUtcMs;
    record.originFilter = filter.origin;
    record.filtersJson = QStringLiteral("{\"subjectId\":%1,\"deviceId\":%2,\"sessionId\":%3,\"bucketMs\":%4}")
        .arg(filter.subjectId).arg(filter.deviceId).arg(filter.sessionId).arg(filter.bucketMs);
    record.displayTimezoneId = zone.id();
    record.outputDisplayName = fileName;
    storage::StorageError storageError;
    if (repository.insertExportRecord(record, &storageError) < 0) {
        setError(error, QStringLiteral("报告已生成但审计记录失败：%1").arg(storageError.message));
        return false;
    }
    if (savedPath) {
        *savedPath = path;
    }
    return true;
}

} // namespace pulselab::services
