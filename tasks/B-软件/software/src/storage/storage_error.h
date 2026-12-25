#pragma once

#include <QSqlError>
#include <QString>

namespace pulselab::storage {

/** A stable machine-readable code plus a diagnostic safe for logs/dialogs. */
struct StorageError {
    QString code;
    QString message;

    bool isError() const { return !code.isEmpty(); }
};

/** SQLite constraint/trigger failures receive their own stable category. */
StorageError classifySqlError(const QSqlError &sqlError, const QString &context);
void setStorageError(StorageError *error, const QString &code, const QString &message);

} // namespace pulselab::storage
