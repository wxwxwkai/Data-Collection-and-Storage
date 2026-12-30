#include "storage/migrations.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

static bool initializeDbResources()
{
    // Q_INIT_RESOURCE must be invoked from the global namespace, otherwise its
    // forward declaration is scoped and the static resource object is not linked.
    Q_INIT_RESOURCE(db);
    return true;
}

namespace pulselab::storage {

namespace {

const char *kMarker = "-- @@statement";

QString normalizedText(const QString &text)
{
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return normalized.trimmed();
}

bool hasSqlContent(const QString &fragment)
{
    const QStringList lines = fragment.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty() && !trimmed.startsWith(QStringLiteral("--"))) {
            return true;
        }
    }
    return false;
}

QStringList splitStatements(const QString &normalized)
{
    QStringList result;
    QString current;
    const QStringList lines = normalized.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.trimmed() == QString::fromLatin1(kMarker)) {
            // A file may have a comment-only preamble before its first marker;
            // that is documentation, not an executable SQL statement.
            if (hasSqlContent(current)) {
                result.append(current.trimmed());
            }
            current.clear();
        } else {
            current += line;
            current += QLatin1Char('\n');
        }
    }
    if (hasSqlContent(current)) {
        result.append(current.trimmed());
    }
    return result;
}

QString sha256(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool tableExists(const QSqlDatabase &database, const QString &name)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?"));
    query.addBindValue(name);
    return query.exec() && query.next();
}

} // namespace

QList<MigrationInfo> migrationCatalog(StorageError *error)
{
    static const bool resourcesReady = initializeDbResources();
    Q_UNUSED(resourcesReady);
    if (error) {
        *error = StorageError{};
    }
    QList<MigrationInfo> catalog;
    const QDir directory(QStringLiteral(":/pulselab/db/migrations"));
    const QStringList files = directory.entryList(
        QStringList{QStringLiteral("*.sql")}, QDir::Files, QDir::Name);
    const QRegularExpression fileNamePattern(QStringLiteral("^(\\d{4})_([a-z0-9_]+)\\.sql$"));
    for (const QString &fileName : files) {
        const QRegularExpressionMatch match = fileNamePattern.match(fileName);
        if (!match.hasMatch()) {
            setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                            QStringLiteral("Invalid migration file name: %1").arg(fileName));
            return {};
        }
        QFile file(directory.filePath(fileName));
        if (!file.open(QIODevice::ReadOnly)) {
            setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                            QStringLiteral("Cannot read embedded migration %1").arg(fileName));
            return {};
        }
        const QString normalized = normalizedText(QString::fromUtf8(file.readAll()));
        const QStringList statements = splitStatements(normalized);
        if (statements.isEmpty()) {
            setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                            QStringLiteral("Embedded migration %1 contains no statements").arg(fileName));
            return {};
        }
        MigrationInfo info;
        info.version = match.captured(1).toInt();
        info.name = match.captured(2);
        info.statements = statements;
        info.checksum = sha256(normalized);
        if (catalog.isEmpty() && info.version != 1) {
            setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                            QStringLiteral("The migration catalog must start at version 1."));
            return {};
        }
        if (!catalog.isEmpty()
            && (info.version != catalog.last().version + 1
                || info.name == catalog.last().name)) {
            setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                            QStringLiteral("Migration versions must be consecutive and names unique: %1").arg(fileName));
            return {};
        }
        catalog.append(info);
    }
    if (catalog.isEmpty()) {
        setStorageError(error, QStringLiteral("MIGRATION_CATALOG"),
                        QStringLiteral("No embedded database migrations were found."));
    }
    return catalog;
}

bool verifyMigrationHistory(const QSqlDatabase &database, int *schemaVersion,
                            StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    if (schemaVersion) {
        *schemaVersion = 0;
    }
    StorageError catalogError;
    const QList<MigrationInfo> catalog = migrationCatalog(&catalogError);
    if (catalogError.isError()) {
        if (error) {
            *error = catalogError;
        }
        return false;
    }
    if (!tableExists(database, QStringLiteral("schema_migrations"))) {
        setStorageError(error, QStringLiteral("SCHEMA_MISSING"),
                        QStringLiteral("schema_migrations is absent."));
        return false;
    }
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
            "SELECT version, name, checksum FROM schema_migrations ORDER BY version"))) {
        const StorageError sql = classifySqlError(query.lastError(),
                                                  QStringLiteral("verify migration history"));
        if (error) {
            *error = sql;
        }
        return false;
    }
    QList<QStringList> rows;
    while (query.next()) {
        rows.append(QStringList{query.value(0).toString(), query.value(1).toString(),
                                query.value(2).toString()});
    }
    if (rows.size() != catalog.size()) {
        setStorageError(error, QStringLiteral("SCHEMA_VERSION_MISMATCH"),
                        QStringLiteral("Database has %1 applied migrations; this build expects %2.")
                            .arg(rows.size()).arg(catalog.size()));
        return false;
    }
    for (int i = 0; i < catalog.size(); ++i) {
        const MigrationInfo &known = catalog.at(i);
        if (rows.at(i).at(0).toInt() != known.version
            || rows.at(i).at(1) != known.name) {
            setStorageError(error, QStringLiteral("SCHEMA_VERSION_MISMATCH"),
                            QStringLiteral("Applied migration %1 does not match this build's version/name.")
                                .arg(known.version));
            return false;
        }
        if (rows.at(i).at(2) != known.checksum) {
            setStorageError(error, QStringLiteral("SCHEMA_CHECKSUM_MISMATCH"),
                            QStringLiteral("Applied migration %1 has an unexpected checksum.").arg(known.version));
            return false;
        }
    }
    if (schemaVersion) {
        *schemaVersion = catalog.last().version;
    }
    return true;
}

MigrationReport applyMigrations(QSqlDatabase database, StorageError *error, int maximumVersion)
{
    if (error) {
        *error = StorageError{};
    }
    MigrationReport report;
    StorageError catalogError;
    const QList<MigrationInfo> catalog = migrationCatalog(&catalogError);
    if (catalogError.isError()) {
        if (error) {
            *error = catalogError;
        }
        return {};
    }
    QSqlQuery bootstrap(database);
    const QString historySql = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS schema_migrations ("
        "version INTEGER PRIMARY KEY CHECK(version >= 1), "
        "name TEXT NOT NULL UNIQUE, checksum TEXT NOT NULL, "
        "applied_at_utc_ms INTEGER NOT NULL CHECK(applied_at_utc_ms >= 0)"
        ") STRICT");
    if (!bootstrap.exec(historySql)) {
        const StorageError sql = classifySqlError(bootstrap.lastError(),
                                                  QStringLiteral("create schema_migrations"));
        if (error) {
            *error = sql;
        }
        return {};
    }

    // Verify every already-applied row before considering what remains. In
    // particular, refuse to silently run old code against a newer database.
    QSqlQuery appliedQuery(database);
    if (!appliedQuery.exec(QStringLiteral(
            "SELECT version, name, checksum FROM schema_migrations ORDER BY version"))) {
        const StorageError sql = classifySqlError(appliedQuery.lastError(),
                                                  QStringLiteral("read migration history"));
        if (error) {
            *error = sql;
        }
        return {};
    }
    QList<int> applied;
    while (appliedQuery.next()) {
        const int version = appliedQuery.value(0).toInt();
        const QString name = appliedQuery.value(1).toString();
        const QString checksum = appliedQuery.value(2).toString();
        const auto it = std::find_if(catalog.cbegin(), catalog.cend(),
                                     [version](const MigrationInfo &entry) {
                                         return entry.version == version;
                                     });
        if (it == catalog.cend()) {
            setStorageError(error, QStringLiteral("SCHEMA_TOO_NEW"),
                            QStringLiteral("Database records unknown migration version %1.").arg(version));
            return {};
        }
        if (it->name != name || it->checksum != checksum) {
            setStorageError(error, QStringLiteral("SCHEMA_CHECKSUM_MISMATCH"),
                            QStringLiteral("Migration %1 differs from the version originally applied.").arg(version));
            return {};
        }
        applied.append(version);
    }
    report.initialVersion = applied.isEmpty() ? 0 : applied.last();
    report.finalVersion = report.initialVersion;

    for (const MigrationInfo &migration : catalog) {
        if (maximumVersion >= 0 && migration.version > maximumVersion) {
            break;
        }
        if (applied.contains(migration.version)) {
            continue;
        }
        if (migration.version != report.finalVersion + 1) {
            setStorageError(error, QStringLiteral("MIGRATION_GAP"),
                            QStringLiteral("Cannot apply migration %1 after schema version %2.")
                                .arg(migration.version).arg(report.finalVersion));
            return report;
        }
        if (!database.transaction()) {
            const StorageError sql = classifySqlError(database.lastError(),
                                                      QStringLiteral("begin migration %1").arg(migration.version));
            if (error) {
                *error = sql;
            }
            return report;
        }
        for (int i = 0; i < migration.statements.size(); ++i) {
            QSqlQuery statement(database);
            if (!statement.exec(migration.statements.at(i))) {
                const StorageError sql = classifySqlError(statement.lastError(),
                    QStringLiteral("migration %1 statement %2").arg(migration.version).arg(i + 1));
                if (error) {
                    *error = sql;
                }
                database.rollback();
                return report;
            }
        }
        QSqlQuery record(database);
        record.prepare(QStringLiteral(
            "INSERT INTO schema_migrations(version, name, checksum, applied_at_utc_ms) VALUES(?, ?, ?, ?)"));
        record.addBindValue(migration.version);
        record.addBindValue(migration.name);
        record.addBindValue(migration.checksum);
        record.addBindValue(QDateTime::currentMSecsSinceEpoch());
        if (!record.exec()) {
            const StorageError sql = classifySqlError(record.lastError(),
                                                      QStringLiteral("record migration %1").arg(migration.version));
            if (error) {
                *error = sql;
            }
            database.rollback();
            return report;
        }
        if (!database.commit()) {
            const StorageError sql = classifySqlError(database.lastError(),
                                                      QStringLiteral("commit migration %1").arg(migration.version));
            if (error) {
                *error = sql;
            }
            database.rollback();
            return report;
        }
        report.finalVersion = migration.version;
        ++report.appliedCount;
    }
    return report;
}

} // namespace pulselab::storage
