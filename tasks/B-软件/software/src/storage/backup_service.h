#pragma once

#include "storage/database.h"

#include <QMap>
#include <QString>

#include <optional>

namespace pulselab::storage {

struct BackupInfo {
    QString backupFile;
    QString manifestFile;
    qint64 createdAtUtcMs = 0;
    int schemaVersion = 0;
    QString sha256;
    qint64 fileSizeBytes = 0;
    QMap<QString, qint64> tableCounts;
};

struct RestoreInfo {
    QString targetRoot;
    QString databasePath;
    int schemaVersion = 0;
    QString sha256;
    QMap<QString, qint64> tableCounts;
};

/**
 * Consistent online backup and verified restore into a separate empty target.
 *
 * Backup uses SQLite VACUUM INTO, never a byte copy of a live WAL database.
 * A sidecar JSON manifest records SHA-256, schema version and exact row counts.
 * Restore validates first, copies into a staging file and never overwrites an
 * existing or non-empty target. It is an offline administration operation.
 */
class BackupService {
public:
    explicit BackupService(Database &database);

    std::optional<BackupInfo> createBackup(const QString &backupDir,
                                           StorageError *error = nullptr) const;

    static bool validateBackupFile(const QString &backupFile,
                                   int *schemaVersion = nullptr,
                                   QString *sha256 = nullptr,
                                   QMap<QString, qint64> *tableCounts = nullptr,
                                   StorageError *error = nullptr);

    static std::optional<RestoreInfo> restoreBackup(const QString &backupFile,
                                                    const QString &targetRoot,
                                                    StorageError *error = nullptr);

private:
    Database &m_database;
};

} // namespace pulselab::storage
