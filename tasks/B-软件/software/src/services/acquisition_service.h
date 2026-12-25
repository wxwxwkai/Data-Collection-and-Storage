#pragma once

#include "domain/acquisition_config.h"
#include "storage/database.h"
#include "storage/storage_repository.h"

#include <QString>

#include <optional>

namespace pulselab::services {

struct ConfigSaveResult {
    bool ok = false;
    storage::ConfigSnapshot snapshot;
    QString message;
};

struct LoadedAcquisitionConfig {
    domain::AcquisitionConfig config;
    storage::ConfigSnapshot snapshot;
};

// An immutable in-memory copy taken when a simulated/replay session starts.
// Later saves add a new snapshot and never mutate this object.
struct FrozenAcquisitionConfig {
    qint64 snapshotId = 0;
    qint64 versionNo = 0;
    qint64 createdAtUtcMs = 0;
    domain::AcquisitionConfig config;
};

// Persists validated configuration as append-only, numbered snapshots. The
// storage layer's 0001 schema already owns config_snapshots; no migration is
// needed for this step.
class AcquisitionService {
public:
    explicit AcquisitionService(storage::Database &database);

    ConfigSaveResult saveConfig(const domain::AcquisitionConfig &config,
                                qint64 createdAtUtcMs = 0,
                                const QString &note = QString());
    std::optional<LoadedAcquisitionConfig> latestConfig(QString *error = nullptr) const;
    std::optional<storage::ConfigSnapshot> latestSnapshot(QString *error = nullptr) const;

    static std::optional<FrozenAcquisitionConfig> freeze(
        const LoadedAcquisitionConfig &loaded, QString *error = nullptr);

private:
    storage::Database &m_database;
    storage::StorageRepository m_repository;
};

} // namespace pulselab::services
