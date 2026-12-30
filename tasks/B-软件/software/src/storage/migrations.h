#pragma once

#include "storage/storage_error.h"

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace pulselab::storage {

struct MigrationInfo {
    int version = 0;
    QString name;
    QString checksum; // SHA-256 of normalized embedded SQL
    QStringList statements;
};

struct MigrationReport {
    int initialVersion = 0;
    int finalVersion = 0;
    int appliedCount = 0;
};

/** Reads the migrations compiled into the library (not from the working directory). */
QList<MigrationInfo> migrationCatalog(StorageError *error = nullptr);

/** Verifies that an existing database has exactly the known, unmodified history. */
bool verifyMigrationHistory(const QSqlDatabase &database, int *schemaVersion,
                            StorageError *error = nullptr);

/**
 * Creates schema_migrations when absent and applies only not-yet-recorded files,
 * in ascending order. Each file and its history row commit atomically. Re-running
 * on the current schema is a no-op. A modified checksum or newer schema aborts.
 * A non-negative maximumVersion stops after that version (used for upgrade tests).
 */
MigrationReport applyMigrations(QSqlDatabase database, StorageError *error = nullptr,
                                int maximumVersion = -1);

} // namespace pulselab::storage
