#include "storage/database.h"

#include "storage/migrations.h"

#include <QAtomicInteger>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace pulselab::storage {

namespace {

QAtomicInteger<quint64> connectionCounter{0};

} // namespace

Database::Database(QString connectionName, QString filePath)
    : m_connectionName(std::move(connectionName))
    , m_filePath(std::move(filePath))
{
}

Database::~Database()
{
    if (m_inTransaction) {
        rollback();
    }
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

std::unique_ptr<Database> Database::open(const StorageLocations &locations, StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    const QFileInfo databaseInfo(locations.databasePath);
    if (databaseInfo.exists() && !databaseInfo.isFile()) {
        setStorageError(error, QStringLiteral("STORAGE_LAYOUT"),
                        QStringLiteral("The database path exists but is not a regular file: %1")
                            .arg(QDir::toNativeSeparators(locations.databasePath)));
        return nullptr;
    }
    const bool existed = databaseInfo.exists();
    if (!locations.prepare(error)) {
        return nullptr;
    }

    const QString suffix = QUuid::createUuid().toString(QUuid::Id128).left(12);
    const QString connectionName = QStringLiteral("pulselab_storage_%1_%2")
        .arg(connectionCounter.fetchAndAddOrdered(1)).arg(suffix);
    std::unique_ptr<Database> instance(new Database(connectionName, locations.databasePath));
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
    db.setDatabaseName(locations.databasePath);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!db.open()) {
        const StorageError sql = classifySqlError(db.lastError(),
                                                  QStringLiteral("open database"));
        if (error) {
            *error = sql;
        }
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        return nullptr;
    }

    bool ok = instance->configure(error);
    if(ok && existed){
        // 升级前用 SQLite 一致性快照保存旧版（含 WAL 中已提交的记录）。
        QSqlQuery version(db);
        if(version.exec("SELECT max(version) FROM schema_migrations") && version.next()
           && (version.value(0).toInt()==4 || version.value(0).toInt()==5)){
            const int existingVersion = version.value(0).toInt();
            version.finish();
            QSqlQuery backup(db);
            backup.prepare("VACUUM INTO ?");
            const QString backupName = existingVersion==4
                ? QStringLiteral("before-board-v5-%1.sqlite3").arg(suffix)
                : QStringLiteral("before-account-health-v6-%1.sqlite3").arg(suffix);
            backup.addBindValue(QDir(locations.backupDir).filePath(backupName));
            if(!backup.exec()){
                ok=false;
                setStorageError(error,"UPGRADE_BACKUP","升级前备份失败，请检查磁盘空间和备份目录。");
            }
        }
    }
    if (ok) {
        StorageError migrationError;
        const MigrationReport report = applyMigrations(db, &migrationError);
        ok = !migrationError.isError();
        if (!ok && error) {
            *error = migrationError;
        }
        if (ok && report.finalVersion < 1) {
            setStorageError(error, QStringLiteral("MIGRATION_FAILED"),
                            QStringLiteral("Database schema was not initialized."));
            ok = false;
        }
    }
    if (ok) {
        int version = 0;
        ok = verifyMigrationHistory(db, &version, error) && version >= 1;
    }
    if (ok) {
        // 权限仅属于当前连接。独立教学工具不登录，登录版在显示工作区前绑定账号。
        QSqlQuery scope(db);
        ok = scope.exec("CREATE TEMP TABLE viewer AS SELECT NULL AS account_id")
            && scope.exec(R"SQL(
                CREATE TEMP VIEW visible_subjects AS
                SELECT s.* FROM main.subjects s CROSS JOIN viewer v
                WHERE v.account_id IS NULL OR EXISTS (
                    SELECT 1 FROM main.app_users a
                    WHERE a.id=v.account_id AND a.is_active=1
                      AND (a.role='ADMIN' OR s.account_owned=0 OR s.id=a.subject_id)
                )
            )SQL")
            && scope.exec("CREATE TEMP VIEW visible_sessions AS SELECT m.* FROM main.sessions m "
                          "JOIN visible_subjects s ON s.id=m.subject_id");
        if (!ok) setStorageError(error, "ACCESS_SCOPE", scope.lastError().text());
    }
    if (!ok) {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        // A failed first migration must not leave a half-initialized file that
        // a later launch would mistake for an existing database.
        if (!existed) {
            QFile::remove(locations.databasePath);
            QFile::remove(locations.databasePath + QStringLiteral("-wal"));
            QFile::remove(locations.databasePath + QStringLiteral("-shm"));
        }
        return nullptr;
    }
    return instance;
}

bool Database::configure(StorageError *error)
{
    QSqlDatabase db = connection();
    QSqlQuery query(db);
    const auto run = [&](const QString &statement, const QString &context) -> bool {
        if (query.exec(statement)) {
            return true;
        }
        const StorageError sql = classifySqlError(query.lastError(), context);
        if (error) {
            *error = sql;
        }
        return false;
    };
    if (!run(QStringLiteral("PRAGMA foreign_keys = ON"), QStringLiteral("enable foreign keys"))) {
        return false;
    }
    if (!run(QStringLiteral("PRAGMA busy_timeout = 5000"), QStringLiteral("set busy timeout"))) {
        return false;
    }
    if (!run(QStringLiteral("PRAGMA journal_mode = WAL"), QStringLiteral("enable WAL"))) {
        return false;
    }
    if (!query.next() || query.value(0).toString().compare(QStringLiteral("wal"), Qt::CaseInsensitive) != 0) {
        setStorageError(error, QStringLiteral("STORAGE_CONFIGURATION"),
                        QStringLiteral("SQLite did not activate WAL journal mode."));
        return false;
    }
    query.finish();
    if (!run(QStringLiteral("PRAGMA synchronous = FULL"), QStringLiteral("set synchronous"))) {
        return false;
    }
    if (!run(QStringLiteral("PRAGMA temp_store = MEMORY"), QStringLiteral("set temp store"))) {
        return false;
    }
    // Prove that the driver accepted the safety setting instead of assuming it.
    if (!query.exec(QStringLiteral("PRAGMA foreign_keys")) || !query.next()
        || query.value(0).toInt() != 1) {
        setStorageError(error, QStringLiteral("STORAGE_CONFIGURATION"),
                        QStringLiteral("SQLite foreign key enforcement is not active."));
        return false;
    }
    return true;
}

QSqlDatabase Database::connection() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool Database::beginImmediate(StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    if (m_inTransaction) {
        setStorageError(error, QStringLiteral("TX_ACTIVE"),
                        QStringLiteral("A storage transaction is already active on this connection."));
        return false;
    }
    QSqlQuery query(connection());
    if (!query.exec(QStringLiteral("BEGIN IMMEDIATE"))) {
        const StorageError sql = classifySqlError(query.lastError(), QStringLiteral("begin write transaction"));
        if (error) {
            *error = sql;
        }
        return false;
    }
    m_inTransaction = true;
    return true;
}

bool Database::commit(StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    if (!m_inTransaction) {
        setStorageError(error, QStringLiteral("TX_NONE"),
                        QStringLiteral("There is no active storage transaction to commit."));
        return false;
    }
    QSqlQuery query(connection());
    if (!query.exec(QStringLiteral("COMMIT"))) {
        const StorageError sql = classifySqlError(query.lastError(), QStringLiteral("commit transaction"));
        if (error) {
            *error = sql;
        }
        return false;
    }
    m_inTransaction = false;
    return true;
}

void Database::rollback()
{
    if (!m_inTransaction) {
        return;
    }
    QSqlQuery query(connection());
    query.exec(QStringLiteral("ROLLBACK"));
    m_inTransaction = false;
}

int Database::schemaVersion(StorageError *error) const
{
    int version = 0;
    if (!verifyMigrationHistory(connection(), &version, error)) {
        return 0;
    }
    return version;
}

} // namespace pulselab::storage
