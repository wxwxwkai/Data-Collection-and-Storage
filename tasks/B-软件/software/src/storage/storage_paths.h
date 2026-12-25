#pragma once

#include "storage/storage_error.h"

#include <QString>

namespace pulselab::storage {

/**
 * One configurable root owns the database, private attachment copies,
 * generated exports and database backups. Paths are absolute and clean.
 */
struct StorageLocations {
    QString rootDir;
    QString databasePath;
    QString backupDir;
    QString exportDir;
    QString attachmentDir;

    static StorageLocations fromRoot(const QString &rootDir);
    /**
     * Priority: explicit override, PULSELAB_DATA_DIR, Qt AppLocalDataLocation.
     * The default therefore lives under the user's local application data,
     * never inside the program directory or source tree.
     */
    static StorageLocations fromEnvironment(const QString &overrideRoot = QString());
    bool prepare(StorageError *error = nullptr) const;
};

QString defaultDataRoot();

} // namespace pulselab::storage
