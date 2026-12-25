#include "storage/storage_error.h"

namespace pulselab::storage {

StorageError classifySqlError(const QSqlError &sqlError, const QString &context)
{
    const QString native = sqlError.nativeErrorCode().trimmed();
    bool numeric = false;
    const int code = native.toInt(&numeric);
    const QString detail = sqlError.databaseText().isEmpty()
        ? sqlError.driverText()
        : sqlError.databaseText();
    const bool constraint = (numeric && (code & 0xff) == 19)
        || detail.contains(QStringLiteral("constraint failed"), Qt::CaseInsensitive)
        || detail.contains(QStringLiteral("constraint violation"), Qt::CaseInsensitive);
    return StorageError{
        constraint ? QStringLiteral("DB_CONSTRAINT") : QStringLiteral("DB_QUERY"),
        context + QStringLiteral(": ") + detail
    };
}

void setStorageError(StorageError *error, const QString &code, const QString &message)
{
    if (error) {
        error->code = code;
        error->message = message;
    }
}

} // namespace pulselab::storage
