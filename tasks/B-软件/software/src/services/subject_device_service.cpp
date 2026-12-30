#include "services/subject_device_service.h"

#include "storage/storage_error.h"

#include <QRandomGenerator>
#include <QSqlQuery>
#include <QDateTime>
#include "storage/database.h"

#include <algorithm>

namespace pulselab::services {

BmiAssessment assessAdultBmi(double heightCm,double weightKg)
{
    BmiAssessment result;
    result.rangeHint=QStringLiteral("中国成人参考：低于18.5偏瘦，18.5–23.9正常，24.0–27.9超重，28.0及以上肥胖。仅供教学参考，不作医学诊断。");
    if(heightCm<=0.0 || weightKg<=0.0)return result;
    const double meters=heightCm/100.0;
    result.bmi=weightKg/(meters*meters);
    if(result.bmi<18.5){result.category=BmiCategory::Underweight;result.label=QStringLiteral("偏瘦");}
    else if(result.bmi<24.0){result.category=BmiCategory::Normal;result.label=QStringLiteral("正常");}
    else if(result.bmi<28.0){result.category=BmiCategory::Overweight;result.label=QStringLiteral("超重");}
    else{result.category=BmiCategory::Obese;result.label=QStringLiteral("肥胖");}
    return result;
}
namespace {

constexpr int kAliasMaxCodePoints = 32;
constexpr int kDeviceNameMaxCodePoints = 64;

DirectoryResult success()
{
    return {};
}

DirectoryResult failure(DirectoryError error, const QString &message)
{
    return DirectoryResult{error, message};
}

bool isForbiddenDirectoryCodePoint(uint codePoint)
{
    return codePoint < 0x20u || (codePoint >= 0x7fu && codePoint <= 0x9fu)
        || codePoint == 0x2028u || codePoint == 0x2029u;
}

bool containsForbiddenControl(const QString &raw)
{
    const QVector<uint> codePoints = raw.toUcs4();
    return std::any_of(codePoints.cbegin(), codePoints.cend(), isForbiddenDirectoryCodePoint);
}

QString normalizedDirectoryText(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    return containsForbiddenControl(trimmed) ? QString() : trimmed;
}

DirectoryResult validateAlias(const QString &raw, QString *normalized)
{
    if (containsForbiddenControl(raw)) {
        return failure(DirectoryError::InvalidSubjectAlias,
                       QStringLiteral("教学假名不能包含换行、制表符或其他控制字符。"));
    }
    const QString value = normalizedDirectoryText(raw);
    if (value.isEmpty()) {
        return failure(DirectoryError::InvalidSubjectAlias,
                       QStringLiteral("请输入教学假名，不能只包含空白。"));
    }
    const int length = value.toUcs4().size();
    if (length > kAliasMaxCodePoints) {
        return failure(DirectoryError::InvalidSubjectAlias,
                       QStringLiteral("教学假名过长，请控制在 1–32 个字符以内。"));
    }
    *normalized = value;
    return success();
}

DirectoryResult validateDeviceName(const QString &raw, QString *normalized)
{
    if (containsForbiddenControl(raw)) {
        return failure(DirectoryError::InvalidDeviceName,
                       QStringLiteral("设备显示名称不能包含换行、制表符或其他控制字符。"));
    }
    const QString value = normalizedDirectoryText(raw);
    if (value.isEmpty()) {
        return failure(DirectoryError::InvalidDeviceName,
                       QStringLiteral("请输入设备显示名称，不能只包含空白。"));
    }
    const int length = value.toUcs4().size();
    if (length > kDeviceNameMaxCodePoints) {
        return failure(DirectoryError::InvalidDeviceName,
                       QStringLiteral("设备显示名称过长，请控制在 1–64 个字符以内。"));
    }
    *normalized = value;
    return success();
}

DirectoryResult storageFailure()
{
    return failure(DirectoryError::Storage,
                   QStringLiteral("本地数据库未能完成该操作，请稍后重试。"));
}

DirectoryResult mapWriteFailure(const storage::StorageError &error,
                                DirectoryError duplicateError,
                                const QString &duplicateMessage,
                                DirectoryError notFoundError,
                                const QString &notFoundMessage,
                                const QString &notFoundCode)
{
    if (error.code == notFoundCode) {
        return failure(notFoundError, notFoundMessage);
    }
    if (error.code == QStringLiteral("DB_CONSTRAINT")) {
        return failure(duplicateError, duplicateMessage);
    }
    return storageFailure();
}

qint64 effectiveUpdateTime(qint64 existingUpdatedAtUtcMs, qint64 requestedUtcMs)
{
    return std::max(existingUpdatedAtUtcMs, std::max<qint64>(0, requestedUtcMs));
}

} // namespace

SubjectDeviceService::SubjectDeviceService(storage::Database &database)
    : m_database(database), m_repository(database)
{
}

std::optional<SubjectProfile> SubjectDeviceService::profile(qint64 subjectId) const
{
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT n.age,n.gender,n.note,count(s.id),max(s.started_at_utc_ms),n.height_cm,n.weight_kg FROM visible_subjects u "
              "LEFT JOIN subject_notes n ON n.subject_id=u.id "
              "LEFT JOIN visible_sessions s ON s.subject_id=u.id AND s.origin='REAL' AND s.ended_at_utc_ms IS NOT NULL "
              "WHERE u.id=? GROUP BY u.id");
    q.addBindValue(subjectId);
    if(!q.exec() || !q.next())return std::nullopt;
    SubjectProfile value;
    value.age=q.value(0).toInt(); value.gender=q.value(1).toString(); value.note=q.value(2).toString();
    value.measurements=q.value(3).toInt(); value.lastTime=q.value(4).toLongLong();
    value.heightCm=q.value(5).isNull()?0.0:q.value(5).toDouble();
    value.weightKg=q.value(6).isNull()?0.0:q.value(6).toDouble();
    return value;
}

bool SubjectDeviceService::saveProfile(qint64 subjectId,const SubjectProfile &value)
{
    if (!m_repository.subject(subjectId)) return false;
    if(value.age<0 || value.age>130 || value.note.size()>240 || value.gender.size()>12)return false;
    if(value.heightCm!=0.0 && (value.heightCm<80.0 || value.heightCm>250.0))return false;
    if(value.weightKg!=0.0 && (value.weightKg<20.0 || value.weightKg>300.0))return false;
    if((value.heightCm>0.0)!=(value.weightKg>0.0))return false;
    QSqlQuery q(m_database.connection());
    q.prepare("INSERT INTO subject_notes(subject_id,age,gender,note,height_cm,weight_kg) VALUES(?,NULLIF(?,0),?,?,NULLIF(?,0),NULLIF(?,0)) "
              "ON CONFLICT(subject_id) DO UPDATE SET age=excluded.age,gender=excluded.gender,note=excluded.note,height_cm=excluded.height_cm,weight_kg=excluded.weight_kg");
    q.addBindValue(subjectId);q.addBindValue(value.age);
    q.addBindValue(value.gender);q.addBindValue(value.note.trimmed());
    q.addBindValue(value.heightCm);q.addBindValue(value.weightKg);
    return q.exec();
}

QString SubjectDeviceService::lastConnection(qint64 deviceId) const
{
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT b.port,s.firmware_version,c.sampling_rate_hz,s.started_at_utc_ms FROM visible_sessions s "
              "JOIN config_snapshots c ON c.id=s.config_snapshot_id LEFT JOIN board_measurements b ON b.session_id=s.id "
              "WHERE s.device_id=? AND s.origin='REAL' ORDER BY s.started_at_utc_ms DESC LIMIT 1");
    q.addBindValue(deviceId);
    if(!q.exec() || !q.next())return "等待首次测量";
    return QString("最近测量  %1    ·    %2    ·    %3 Hz    ·    固件 %4")
        .arg(QDateTime::fromMSecsSinceEpoch(q.value(3).toLongLong()).toString("yyyy-MM-dd HH:mm"),
            q.value(0).toString()).arg(q.value(2).toInt()).arg(q.value(1).toString());
}

DirectoryResult SubjectDeviceService::createSubject(const QString &rawAlias, qint64 nowUtcMs)
{
    QString alias;
    DirectoryResult validation = validateAlias(rawAlias, &alias);
    if (!validation) {
        return validation;
    }
    const qint64 stamp = std::max<qint64>(0, nowUtcMs);
    storage::Subject subject;
    subject.alias = alias;
    subject.isActive = true;
    subject.createdAtUtcMs = stamp;
    subject.updatedAtUtcMs = stamp;
    storage::StorageError error;
    if (m_repository.insertSubject(subject, &error) < 0) {
        return mapWriteFailure(error, DirectoryError::DuplicateSubjectAlias,
                               QStringLiteral("已有同名受测者档案，请更换教学假名。"),
                               DirectoryError::SubjectNotFound, QString(), QString());
    }
    return success();
}

DirectoryResult SubjectDeviceService::renameSubject(qint64 subjectId, const QString &rawAlias,
                                                    qint64 nowUtcMs)
{
    QString alias;
    DirectoryResult validation = validateAlias(rawAlias, &alias);
    if (!validation) {
        return validation;
    }
    storage::StorageError error;
    const std::optional<storage::Subject> existing = m_repository.subject(subjectId, &error);
    if (!existing) {
        return error.isError()
            ? storageFailure()
            : failure(DirectoryError::SubjectNotFound,
                      QStringLiteral("未找到该受测者档案，它可能已被移除。"));
    }
    if (existing->alias == alias) {
        return success();
    }
    if (!m_repository.updateSubjectAlias(
            subjectId, alias, effectiveUpdateTime(existing->updatedAtUtcMs, nowUtcMs), &error)) {
        return mapWriteFailure(error, DirectoryError::DuplicateSubjectAlias,
                               QStringLiteral("已有同名受测者档案，请更换教学假名。"),
                               DirectoryError::SubjectNotFound,
                               QStringLiteral("未找到该受测者档案，它可能已被移除。"),
                               QStringLiteral("SUBJECT_NOT_FOUND"));
    }
    return success();
}

DirectoryResult SubjectDeviceService::setSubjectActive(qint64 subjectId, bool active, qint64 nowUtcMs)
{
    storage::StorageError error;
    const std::optional<storage::Subject> existing = m_repository.subject(subjectId, &error);
    if (!existing) {
        return error.isError()
            ? storageFailure()
            : failure(DirectoryError::SubjectNotFound,
                      QStringLiteral("未找到该受测者档案，它可能已被移除。"));
    }
    if (existing->isActive == active) {
        return success();
    }
    if (!m_repository.setSubjectActive(
            subjectId, active, effectiveUpdateTime(existing->updatedAtUtcMs, nowUtcMs), &error)) {
        return mapWriteFailure(error, DirectoryError::DuplicateSubjectAlias, QString(),
                               DirectoryError::SubjectNotFound,
                               QStringLiteral("未找到该受测者档案，它可能已被移除。"),
                               QStringLiteral("SUBJECT_NOT_FOUND"));
    }
    return success();
}

DirectoryResult SubjectDeviceService::registerSimulatedDevice(const QString &rawDisplayName,
                                                              qint64 nowUtcMs)
{
    QString displayName;
    DirectoryResult validation = validateDeviceName(rawDisplayName, &displayName);
    if (!validation) {
        return validation;
    }
    const qint64 stamp = std::max<qint64>(0, nowUtcMs);
    // This is deliberately a simulated, clearly prefixed identifier. It is
    // never presented as a hardware address or a measured device serial.
    for (int attempt = 0; attempt < 32; ++attempt) {
        const quint32 suffix = QRandomGenerator::global()->bounded(0x1000000u);
        storage::Device device;
        device.deviceCode = QStringLiteral("SIM-%1").arg(suffix, 6, 16, QLatin1Char('0')).toUpper();
        device.displayName = displayName;
        device.origin = QStringLiteral("SIMULATED");
        device.isActive = true;
        device.createdAtUtcMs = stamp;
        device.updatedAtUtcMs = stamp;
        storage::StorageError error;
        if (m_repository.insertDevice(device, &error) >= 0) {
            return success();
        }
        if (error.code != QStringLiteral("DB_CONSTRAINT")) {
            return storageFailure();
        }
    }
    return failure(DirectoryError::DuplicateDeviceCode,
                   QStringLiteral("暂时无法生成唯一的模拟设备编号，请稍后重试。"));
}

DirectoryResult SubjectDeviceService::registerPulseDevice(qint64 stamp)
{
    for (const auto &d : devices()) {
        if (d.deviceCode == "PLS00001")
            return d.isActive ? success() : failure(DirectoryError::DeviceNotFound,"请先在设备管理中启用 PLS00001。");
    }
    storage::Device device;
    device.origin="REAL";
    device.displayName="ESP32 · PLS00001";
    device.deviceCode="PLS00001";
    device.createdAtUtcMs=device.updatedAtUtcMs=stamp;
    return m_repository.insertDevice(device)>0 ? success() : storageFailure();
}

DirectoryResult SubjectDeviceService::renameDevice(qint64 deviceId, const QString &rawDisplayName,
                                                    qint64 nowUtcMs)
{
    QString displayName;
    DirectoryResult validation = validateDeviceName(rawDisplayName, &displayName);
    if (!validation) {
        return validation;
    }
    storage::StorageError error;
    const std::optional<storage::Device> existing = m_repository.device(deviceId, &error);
    if (!existing) {
        return error.isError()
            ? storageFailure()
            : failure(DirectoryError::DeviceNotFound,
                      QStringLiteral("未找到该设备记录，它可能已被移除。"));
    }
    if (existing->displayName == displayName) {
        return success();
    }
    if (!m_repository.updateDeviceDisplayName(
            deviceId, displayName, effectiveUpdateTime(existing->updatedAtUtcMs, nowUtcMs), &error)) {
        return mapWriteFailure(error, DirectoryError::InvalidDeviceName, QString(),
                               DirectoryError::DeviceNotFound,
                               QStringLiteral("未找到该设备记录，它可能已被移除。"),
                               QStringLiteral("DEVICE_NOT_FOUND"));
    }
    return success();
}

DirectoryResult SubjectDeviceService::setDeviceActive(qint64 deviceId, bool active, qint64 nowUtcMs)
{
    storage::StorageError error;
    const std::optional<storage::Device> existing = m_repository.device(deviceId, &error);
    if (!existing) {
        return error.isError()
            ? storageFailure()
            : failure(DirectoryError::DeviceNotFound,
                      QStringLiteral("未找到该设备记录，它可能已被移除。"));
    }
    if (existing->isActive == active) {
        return success();
    }
    if (!m_repository.setDeviceActive(
            deviceId, active, effectiveUpdateTime(existing->updatedAtUtcMs, nowUtcMs), &error)) {
        return mapWriteFailure(error, DirectoryError::InvalidDeviceName, QString(),
                               DirectoryError::DeviceNotFound,
                               QStringLiteral("未找到该设备记录，它可能已被移除。"),
                               QStringLiteral("DEVICE_NOT_FOUND"));
    }
    return success();
}

QVector<storage::Subject> SubjectDeviceService::subjects(QString *errorMessage) const
{
    if (errorMessage) {
        errorMessage->clear();
    }
    storage::StorageError error;
    QVector<storage::Subject> rows = m_repository.subjects(&error);
    if (error.isError()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("本地数据库：%1").arg(error.message);
        }
        return {};
    }
    return rows;
}

QVector<storage::Device> SubjectDeviceService::devices(QString *errorMessage) const
{
    if (errorMessage) {
        errorMessage->clear();
    }
    storage::StorageError error;
    QVector<storage::Device> rows = m_repository.devices(&error);
    if (error.isError()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("本地数据库：%1").arg(error.message);
        }
        return {};
    }
    return rows;
}

} // namespace pulselab::services
