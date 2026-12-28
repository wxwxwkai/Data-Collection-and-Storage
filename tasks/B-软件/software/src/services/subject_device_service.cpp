#include "services/subject_device_service.h"

#include "storage/storage_error.h"

#include <QRandomGenerator>

#include <algorithm>

namespace pulselab::services {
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
                       QStringLiteral("请输入模拟设备的显示名称，不能只包含空白。"));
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
    : m_repository(database)
{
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
