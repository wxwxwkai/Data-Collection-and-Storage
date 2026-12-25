#pragma once

#include "storage/storage_error.h"
#include "storage/storage_paths.h"

#include <QSqlDatabase>
#include <QString>

#include <memory>

namespace pulselab::storage {

/**
 * Owns one named QSQLITE connection. Opening creates missing directories and
 * files, enforces foreign keys and WAL durability settings, and migrates a
 * blank or older database. Copying is disabled; QSqlDatabase handles returned
 * by connection() borrow this object's lifetime.
 */
class Database {
public:
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    static std::unique_ptr<Database> open(const StorageLocations &locations,
                                          StorageError *error = nullptr);

    QSqlDatabase connection() const;
    QString filePath() const { return m_filePath; }
    QString connectionName() const { return m_connectionName; }

    /** Explicit SQLite BEGIN IMMEDIATE. Nesting is rejected, never silently ignored. */
    bool beginImmediate(StorageError *error = nullptr);
    bool commit(StorageError *error = nullptr);
    void rollback();
    bool inTransaction() const { return m_inTransaction; }
    int schemaVersion(StorageError *error = nullptr) const;

private:
    Database(QString connectionName, QString filePath);
    bool configure(StorageError *error);

    QString m_connectionName;
    QString m_filePath;
    bool m_inTransaction = false;
};

} // namespace pulselab::storage
