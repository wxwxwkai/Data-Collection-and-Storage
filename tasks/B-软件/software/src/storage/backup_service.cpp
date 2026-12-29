#include "storage/backup_service.h"
#include "storage/migrations.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QSaveFile>
#include <QUuid>
#include <QVariant>

namespace pulselab::storage {

namespace {

const QStringList &expectedTables()
{
    static const QStringList tables = {
        QStringLiteral("schema_migrations"),
        QStringLiteral("subjects"),
        QStringLiteral("devices"),
        QStringLiteral("config_snapshots"),
        QStringLiteral("alert_rules"),
        QStringLiteral("sessions"),
        QStringLiteral("raw_samples"),
        QStringLiteral("acquisition_gaps"),
        QStringLiteral("processed_samples"),
        QStringLiteral("processed_results"),
        QStringLiteral("alerts"),
        QStringLiteral("alert_acks"),
        QStringLiteral("calibration_records"),
        QStringLiteral("export_records"),
        QStringLiteral("board_measurements"),
        QStringLiteral("board_events"),
        QStringLiteral("subject_notes"),
        QStringLiteral("app_users")
    };
    return tables;
}

void clearError(StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
}

void setQueryError(StorageError *error, const QSqlQuery &query, const QString &context)
{
    if (error) {
        *error = classifySqlError(query.lastError(), context);
    }
}

bool digestFile(const QString &path, QString *digest, qint64 *size, StorageError *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setStorageError(error, QStringLiteral("BACKUP_FILE_UNREADABLE"),
                        QStringLiteral("Cannot read backup file: %1 (%2)")
                            .arg(QDir::toNativeSeparators(path), file.errorString()));
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        setStorageError(error, QStringLiteral("BACKUP_FILE_UNREADABLE"),
                        QStringLiteral("Cannot hash backup file: %1").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    if (digest) {
        *digest = QString::fromLatin1(hash.result().toHex());
    }
    if (size) {
        *size = file.size();
    }
    return true;
}

QString manifestPathFor(const QString &backupFile)
{
    const QFileInfo info(backupFile);
    return info.dir().filePath(info.completeBaseName() + QStringLiteral(".json"));
}

QStringList userTables(const QSqlDatabase &database)
{
    QStringList names;
    QSqlQuery query(database);
    if (query.exec(QStringLiteral(
            "SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' ORDER BY name"))) {
        while (query.next()) {
            names.append(query.value(0).toString());
        }
    }
    return names;
}

bool readCounts(const QSqlDatabase &database, QMap<QString, qint64> *counts, StorageError *error)
{
    QMap<QString, qint64> result;
    for (const QString &table : expectedTables()) {
        QSqlQuery query(database);
        // Table names come only from the fixed list above, never from input.
        if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM \"%1\"").arg(table)) || !query.next()) {
            setQueryError(error, query, QStringLiteral("count backup table %1").arg(table));
            return false;
        }
        result.insert(table, query.value(0).toLongLong());
    }
    if (counts) {
        *counts = result;
    }
    return true;
}

bool verifyManifest(const QString &backupFile, int schemaVersion, const QString &sha256,
                    qint64 fileSize, StorageError *error)
{
    const QString manifestFile = manifestPathFor(backupFile);
    if (!QFileInfo::exists(manifestFile)) {
        // Adopting a raw .sqlite3 file is allowed, but then only the structural,
        // integrity, schema and digest checks below vouch for it.
        return true;
    }
    QFile file(manifestFile);
    if (!file.open(QIODevice::ReadOnly)) {
        setStorageError(error, QStringLiteral("BACKUP_MANIFEST_UNREADABLE"),
                        QStringLiteral("Cannot read backup manifest: %1").arg(QDir::toNativeSeparators(manifestFile)));
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setStorageError(error, QStringLiteral("BACKUP_MANIFEST_INVALID"),
                        QStringLiteral("Backup manifest is not valid JSON: %1").arg(parseError.errorString()));
        return false;
    }
    const QJsonObject root = document.object();
    const QString expectedSha = root.value(QStringLiteral("sha256")).toString();
    const qint64 expectedSize = static_cast<qint64>(root.value(QStringLiteral("file_size_bytes")).toDouble(-1));
    const int expectedVersion = root.value(QStringLiteral("schema_version")).toInt(-1);
    if (expectedSha.compare(sha256, Qt::CaseInsensitive) != 0 || expectedSize != fileSize) {
        setStorageError(error, QStringLiteral("BACKUP_CHECKSUM_MISMATCH"),
                        QStringLiteral("Backup bytes do not match the accompanying manifest."));
        return false;
    }
    if (expectedVersion != schemaVersion) {
        setStorageError(error, QStringLiteral("BACKUP_SCHEMA_MISMATCH"),
                        QStringLiteral("Backup schema version does not match its manifest."));
        return false;
    }
    return true;
}

} // namespace

BackupService::BackupService(Database &database)
    : m_database(database)
{
}

std::optional<BackupInfo> BackupService::createBackup(const QString &backupDir,
                                                      StorageError *error) const
{
    clearError(error);
    if (m_database.inTransaction()) {
        setStorageError(error, QStringLiteral("BACKUP_TRANSACTION_ACTIVE"),
                        QStringLiteral("Commit or roll back the active transaction before creating a backup."));
        return std::nullopt;
    }
    if (backupDir.trimmed().isEmpty()) {
        setStorageError(error, QStringLiteral("BACKUP_DIRECTORY"),
                        QStringLiteral("The backup directory must not be empty."));
        return std::nullopt;
    }
    const QString dirPath = QDir::cleanPath(QDir(backupDir).absolutePath());
    if (!QDir().mkpath(dirPath) || !QFileInfo(dirPath).isDir()) {
        setStorageError(error, QStringLiteral("BACKUP_DIRECTORY"),
                        QStringLiteral("Cannot create backup directory: %1").arg(QDir::toNativeSeparators(dirPath)));
        return std::nullopt;
    }
    const qint64 createdAt = QDateTime::currentMSecsSinceEpoch();
    const QString stamp = QDateTime::fromMSecsSinceEpoch(createdAt).toUTC()
                              .toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QString suffix = QUuid::createUuid().toString(QUuid::Id128).left(8);
    const QString finalPath = QDir(dirPath).filePath(
        QStringLiteral("pulselab-%1-%2.sqlite3").arg(stamp, suffix));
    const QString partialPath = finalPath + QStringLiteral(".partial");

    // VACUUM INTO produces a transactionally consistent standalone database
    // from the live WAL connection, without copying -wal/-shm sidecars.
    QString escaped = partialPath;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
    {
        QSqlQuery query(m_database.connection());
        if (!query.exec(QStringLiteral("VACUUM INTO '%1'").arg(escaped))) {
            setQueryError(error, query, QStringLiteral("create consistent backup"));
            QFile::remove(partialPath);
            return std::nullopt;
        }
    }

    int schemaVersion = 0;
    QString sha256;
    QMap<QString, qint64> counts;
    if (!validateBackupFile(partialPath, &schemaVersion, &sha256, &counts, error)) {
        QFile::remove(partialPath);
        return std::nullopt;
    }
    if (!QFile::rename(partialPath, finalPath)) {
        setStorageError(error, QStringLiteral("BACKUP_RENAME"),
                        QStringLiteral("Cannot finalize backup file: %1").arg(QDir::toNativeSeparators(finalPath)));
        QFile::remove(partialPath);
        return std::nullopt;
    }
    const QFileInfo finalInfo(finalPath);
    const QString manifestFile = manifestPathFor(finalPath);

    QJsonObject tables;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        tables.insert(it.key(), static_cast<double>(it.value()));
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("pulselab-backup-manifest"));
    root.insert(QStringLiteral("format_version"), 1);
    root.insert(QStringLiteral("backup_file"), finalInfo.fileName());
    root.insert(QStringLiteral("created_at_utc_ms"), static_cast<double>(createdAt));
    root.insert(QStringLiteral("schema_version"), schemaVersion);
    root.insert(QStringLiteral("sha256"), sha256);
    root.insert(QStringLiteral("file_size_bytes"), static_cast<double>(finalInfo.size()));
    root.insert(QStringLiteral("tables"), tables);

    QSaveFile manifest(manifestFile);
    if (!manifest.open(QIODevice::WriteOnly)
        || manifest.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0
        || !manifest.commit()) {
        setStorageError(error, QStringLiteral("BACKUP_MANIFEST_WRITE"),
                        QStringLiteral("Cannot write backup manifest: %1").arg(QDir::toNativeSeparators(manifestFile)));
        QFile::remove(finalPath);
        return std::nullopt;
    }
    BackupInfo info;
    info.backupFile = finalPath;
    info.manifestFile = manifestFile;
    info.createdAtUtcMs = createdAt;
    info.schemaVersion = schemaVersion;
    info.sha256 = sha256;
    info.fileSizeBytes = finalInfo.size();
    info.tableCounts = counts;
    return info;
}

bool BackupService::validateBackupFile(const QString &backupFile,
                                        int *schemaVersion, QString *sha256,
                                        QMap<QString, qint64> *tableCounts,
                                        StorageError *error)
{
    clearError(error);
    const QFileInfo info(QDir::cleanPath(QDir(backupFile).absolutePath()));
    if (!info.exists() || !info.isFile() || info.size() <= 0) {
        setStorageError(error, QStringLiteral("BACKUP_FILE_MISSING"),
                        QStringLiteral("Backup file does not exist or is empty: %1")
                            .arg(QDir::toNativeSeparators(backupFile)));
        return false;
    }
    QString actualSha;
    qint64 actualSize = 0;
    if (!digestFile(info.absoluteFilePath(), &actualSha, &actualSize, error)) {
        return false;
    }
    const QString connectionName = QStringLiteral("pulselab_backup_check_%1")
        .arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
    bool ok = false;
    int version = 0;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(info.absoluteFilePath());
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!database.open()) {
            const StorageError sql = classifySqlError(database.lastError(),
                                                      QStringLiteral("open backup for validation"));
            if (error) {
                *error = sql;
            }
        } else {
            ok = true;
            {
                QSqlQuery integrity(database);
                QStringList messages;
                if (!integrity.exec(QStringLiteral("PRAGMA integrity_check"))) {
                    setQueryError(error, integrity, QStringLiteral("backup integrity_check"));
                    ok = false;
                } else {
                    while (integrity.next()) {
                        messages.append(integrity.value(0).toString());
                    }
                    if (messages.size() != 1 || messages.first().compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0) {
                        setStorageError(error, QStringLiteral("BACKUP_INTEGRITY_FAILED"),
                                        QStringLiteral("SQLite integrity_check failed: %1").arg(messages.join(QStringLiteral("; "))));
                        ok = false;
                    }
                }
            }
            if (ok) {
                QSqlQuery foreignKeys(database);
                if (!foreignKeys.exec(QStringLiteral("PRAGMA foreign_key_check"))) {
                    setQueryError(error, foreignKeys, QStringLiteral("backup foreign_key_check"));
                    ok = false;
                } else if (foreignKeys.next()) {
                    setStorageError(error, QStringLiteral("BACKUP_FOREIGN_KEY_FAILED"),
                                    QStringLiteral("foreign_key_check found an orphan in table %1 (row %2).")
                                        .arg(foreignKeys.value(0).toString(), foreignKeys.value(1).toString()));
                    ok = false;
                }
            }
            if (ok) {
                QStringList expected = expectedTables();
                expected.sort();
                const QStringList actual = userTables(database);
                if (actual != expected) {
                    setStorageError(error, QStringLiteral("BACKUP_TABLE_SET_MISMATCH"),
                                    QStringLiteral("Backup tables differ from the expected PulseLab schema."));
                    ok = false;
                }
            }
            if (ok) {
                ok = verifyMigrationHistory(database, &version, error);
            }
            if (ok) {
                ok = readCounts(database, tableCounts, error);
            }
            database.close();
        }
        database = QSqlDatabase();
    }
    QSqlDatabase::removeDatabase(connectionName);
    if (!ok) {
        return false;
    }
    if (!verifyManifest(info.absoluteFilePath(), version, actualSha, actualSize, error)) {
        return false;
    }
    if (schemaVersion) {
        *schemaVersion = version;
    }
    if (sha256) {
        *sha256 = actualSha;
    }
    return true;
}

std::optional<RestoreInfo> BackupService::restoreBackup(const QString &backupFile,
                                                        const QString &targetRoot,
                                                        StorageError *error)
{
    clearError(error);
    if (targetRoot.trimmed().isEmpty()) {
        setStorageError(error, QStringLiteral("RESTORE_TARGET_EMPTY_PATH"),
                        QStringLiteral("Restore needs an explicit empty target directory."));
        return std::nullopt;
    }
    const QString absoluteTarget = QDir::cleanPath(QDir(targetRoot).absolutePath());
    const bool targetExisted = QFileInfo::exists(absoluteTarget);
    if (targetExisted) {
        const QFileInfo targetInfo(absoluteTarget);
        if (!targetInfo.isDir()) {
            setStorageError(error, QStringLiteral("RESTORE_TARGET_NOT_DIRECTORY"),
                            QStringLiteral("Restore target is not a directory: %1").arg(QDir::toNativeSeparators(absoluteTarget)));
            return std::nullopt;
        }
        const QStringList existing = QDir(absoluteTarget).entryList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        if (!existing.isEmpty()) {
            setStorageError(error, QStringLiteral("RESTORE_TARGET_NOT_EMPTY"),
                            QStringLiteral("Restore target must be empty; nothing was overwritten: %1")
                                .arg(QDir::toNativeSeparators(absoluteTarget)));
            return std::nullopt;
        }
    }
    int version = 0;
    QString sha256;
    QMap<QString, qint64> counts;
    if (!validateBackupFile(backupFile, &version, &sha256, &counts, error)) {
        return std::nullopt;
    }
    const StorageLocations target = StorageLocations::fromRoot(absoluteTarget);
    const auto cleanup = [&]() {
        if (QFileInfo::exists(target.rootDir)) {
            QDir(target.rootDir).removeRecursively();
        }
        if (targetExisted) {
            QDir().mkpath(target.rootDir);
        }
    };
    if (!target.prepare(error)) {
        cleanup();
        return std::nullopt;
    }
    const QString source = QFileInfo(backupFile).absoluteFilePath();
    const QString staging = target.databasePath + QStringLiteral(".restoring");
    if (!QFile::copy(source, staging)) {
        setStorageError(error, QStringLiteral("RESTORE_COPY_FAILED"),
                        QStringLiteral("Cannot copy the verified backup into the target directory."));
        cleanup();
        return std::nullopt;
    }
    QString stagingSha;
    qint64 stagingSize = 0;
    if (!digestFile(staging, &stagingSha, &stagingSize, error) || stagingSha != sha256) {
        if (!error || !error->isError()) {
            setStorageError(error, QStringLiteral("RESTORE_COPY_CORRUPT"),
                            QStringLiteral("Copied staging database does not match the verified backup digest."));
        }
        cleanup();
        return std::nullopt;
    }
    if (!QFile::rename(staging, target.databasePath)) {
        setStorageError(error, QStringLiteral("RESTORE_FINALIZE_FAILED"),
                        QStringLiteral("Cannot place the restored database at its final path."));
        cleanup();
        return std::nullopt;
    }
    // Recheck the actual file now at the destination, not just the source.
    if (!validateBackupFile(target.databasePath, &version, &sha256, &counts, error)) {
        cleanup();
        return std::nullopt;
    }
    RestoreInfo result;
    result.targetRoot = target.rootDir;
    result.databasePath = target.databasePath;
    result.schemaVersion = version;
    result.sha256 = sha256;
    result.tableCounts = counts;
    return result;
}

} // namespace pulselab::storage
