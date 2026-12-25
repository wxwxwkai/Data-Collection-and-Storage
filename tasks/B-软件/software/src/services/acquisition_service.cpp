#include "services/acquisition_service.h"

#include <QDateTime>
#include <QJsonDocument>

namespace pulselab::services {

AcquisitionService::AcquisitionService(storage::Database &database)
    : m_database(database)
    , m_repository(database)
{
}

ConfigSaveResult AcquisitionService::saveConfig(const domain::AcquisitionConfig &config,
                                                 qint64 createdAtUtcMs, const QString &note)
{
    ConfigSaveResult result;
    const domain::ConfigValidation validation = domain::validateAcquisitionConfig(config);
    if (!validation.ok()) {
        result.message = validation.message;
        return result;
    }

    storage::StorageError storageError;
    storage::ConfigSnapshot snapshot;
    snapshot.createdAtUtcMs = createdAtUtcMs > 0 ? createdAtUtcMs
                                                : QDateTime::currentMSecsSinceEpoch();
    snapshot.samplingRateHz = config.samplingRateHz;
    snapshot.filterMethod = domain::filterMethodKey(config.filterMethod);
    snapshot.filterParamsJson = QString::fromUtf8(
        QJsonDocument(domain::filterParamsJson(config)).toJson(QJsonDocument::Compact));
    snapshot.hrWindowMs = config.hrWindowMs;
    snapshot.hrParamsJson = QString::fromUtf8(
        QJsonDocument(domain::heartRateParamsJson(config)).toJson(QJsonDocument::Compact));
    snapshot.note = note.trimmed().left(200);
    if (snapshot.note.isEmpty()) {
        snapshot.note = QStringLiteral("PulseLab 配置保存");
    }

    qint64 assignedVersion = 0;
    const qint64 id = m_repository.insertNextConfigSnapshot(snapshot, &assignedVersion,
                                                            &storageError);
    if (id <= 0 || assignedVersion <= 0 || storageError.isError()) {
        result.message = QStringLiteral("配置快照写入失败：%1").arg(storageError.message);
        return result;
    }
    snapshot.id = id;
    snapshot.versionNo = assignedVersion;
    result.ok = true;
    result.snapshot = snapshot;
    result.message = QStringLiteral("已保存配置快照 v%1").arg(snapshot.versionNo);
    return result;
}

std::optional<storage::ConfigSnapshot> AcquisitionService::latestSnapshot(QString *error) const
{
    if (error) {
        error->clear();
    }
    storage::StorageError storageError;
    const std::optional<storage::ConfigSnapshot> latest = m_repository.latestConfigSnapshot(&storageError);
    if (storageError.isError()) {
        if (error) {
            *error = storageError.message;
        }
        return std::nullopt;
    }
    return latest;
}

std::optional<LoadedAcquisitionConfig> AcquisitionService::latestConfig(QString *error) const
{
    const std::optional<storage::ConfigSnapshot> snapshot = latestSnapshot(error);
    if (!snapshot) {
        return std::nullopt;
    }
    domain::AcquisitionConfig config;
    QString parseError;
    if (!domain::configFromStoredParts(snapshot->samplingRateHz, snapshot->filterMethod,
                                       snapshot->filterParamsJson, snapshot->hrWindowMs,
                                       snapshot->hrParamsJson, &config, &parseError)) {
        if (error) {
            *error = QStringLiteral("配置快照 v%1 无法解析：%2")
                         .arg(snapshot->versionNo).arg(parseError);
        }
        return std::nullopt;
    }
    return LoadedAcquisitionConfig{config, *snapshot};
}

std::optional<FrozenAcquisitionConfig> AcquisitionService::freeze(
    const LoadedAcquisitionConfig &loaded, QString *error)
{
    if (error) {
        error->clear();
    }
    const domain::ConfigValidation validation =
        domain::validateAcquisitionConfig(loaded.config);
    if (!validation.ok() || loaded.snapshot.versionNo <= 0
        || loaded.snapshot.id <= 0) {
        if (error) {
            *error = validation.ok() ? QStringLiteral("配置快照标识无效。") : validation.message;
        }
        return std::nullopt;
    }
    return FrozenAcquisitionConfig{loaded.snapshot.id, loaded.snapshot.versionNo,
                                   loaded.snapshot.createdAtUtcMs, loaded.config};
}

} // namespace pulselab::services
