#include "storage/backup_service.h"
#include "storage/database.h"
#include "storage/storage_paths.h"

#include <QCoreApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSqlQuery>
#include <QTextStream>

#include <memory>

using pulselab::storage::BackupInfo;
using pulselab::storage::BackupService;
using pulselab::storage::Database;
using pulselab::storage::RestoreInfo;
using pulselab::storage::StorageError;
using pulselab::storage::StorageLocations;

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

int fail(const StorageError &error)
{
    err() << "ERROR [" << error.code << "] " << error.message << '\n';
    return 2;
}

int failUsage(const QString &message)
{
    err() << "ERROR [DB_USAGE] " << message << "\nRun with --help for usage.\n";
    return 1;
}

void printCounts(const QMap<QString, qint64> &counts)
{
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        out() << "  " << it.key().leftJustified(22, QLatin1Char(' ')) << it.value() << '\n';
    }
}

int commandInitOrInfo(const StorageLocations &locations, bool init)
{
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(locations, &error);
    if (!database) {
        return fail(error);
    }
    out() << (init ? "PulseLab database ready\n" : "PulseLab database\n");
    out() << "  root:           " << QDir::toNativeSeparators(locations.rootDir) << '\n';
    out() << "  database:       " << QDir::toNativeSeparators(locations.databasePath) << '\n';
    out() << "  schema version: " << database->schemaVersion(&error) << '\n';
    if (error.isError()) {
        return fail(error);
    }
    QSqlQuery journal(database->connection());
    if (!journal.exec(QStringLiteral("PRAGMA journal_mode")) || !journal.next()) {
        return fail(pulselab::storage::classifySqlError(journal.lastError(), QStringLiteral("read journal_mode")));
    }
    out() << "  journal mode:   " << journal.value(0).toString() << '\n';
    if (!init) {
        out() << "  tables:\n";
        for (const QString &table : {
                 QStringLiteral("schema_migrations"), QStringLiteral("subjects"), QStringLiteral("devices"),
                 QStringLiteral("config_snapshots"), QStringLiteral("alert_rules"), QStringLiteral("sessions"),
                 QStringLiteral("raw_samples"), QStringLiteral("acquisition_gaps"), QStringLiteral("processed_samples"),
                 QStringLiteral("processed_results"), QStringLiteral("alerts"), QStringLiteral("alert_acks"),
                 QStringLiteral("calibration_records"), QStringLiteral("export_records")}) {
            QSqlQuery query(database->connection());
            if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM \"%1\"").arg(table)) || !query.next()) {
                return fail(pulselab::storage::classifySqlError(query.lastError(), QStringLiteral("count %1").arg(table)));
            }
            out() << "    " << table.leftJustified(22, QLatin1Char(' ')) << query.value(0).toLongLong() << '\n';
        }
    }
    return 0;
}

int commandBackup(const StorageLocations &locations, const QString &destination)
{
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(locations, &error);
    if (!database) {
        return fail(error);
    }
    const QString directory = destination.isEmpty() ? locations.backupDir : destination;
    const std::optional<BackupInfo> info = BackupService(*database).createBackup(directory, &error);
    if (!info) {
        return fail(error);
    }
    out() << "Backup created and validated\n";
    out() << "  backup:        " << QDir::toNativeSeparators(info->backupFile) << '\n';
    out() << "  manifest:      " << QDir::toNativeSeparators(info->manifestFile) << '\n';
    out() << "  schema version:" << ' ' << info->schemaVersion << '\n';
    out() << "  bytes:         " << info->fileSizeBytes << '\n';
    out() << "  sha256:        " << info->sha256 << '\n';
    out() << "  tables:\n";
    printCounts(info->tableCounts);
    return 0;
}

int commandValidate(const QString &backupFile)
{
    StorageError error;
    int version = 0;
    QString sha;
    QMap<QString, qint64> counts;
    if (!BackupService::validateBackupFile(backupFile, &version, &sha, &counts, &error)) {
        return fail(error);
    }
    out() << "Backup validation passed\n";
    out() << "  backup:        " << QDir::toNativeSeparators(QFileInfo(backupFile).absoluteFilePath()) << '\n';
    out() << "  schema version:" << ' ' << version << '\n';
    out() << "  sha256:        " << sha << '\n';
    out() << "  tables:\n";
    printCounts(counts);
    return 0;
}

int commandRestore(const QString &backupFile, const QString &targetRoot)
{
    StorageError error;
    const std::optional<RestoreInfo> info = BackupService::restoreBackup(backupFile, targetRoot, &error);
    if (!info) {
        return fail(error);
    }
    out() << "Restore completed and validated\n";
    out() << "  target:        " << QDir::toNativeSeparators(info->targetRoot) << '\n';
    out() << "  database:      " << QDir::toNativeSeparators(info->databasePath) << '\n';
    out() << "  schema version:" << ' ' << info->schemaVersion << '\n';
    out() << "  sha256:        " << info->sha256 << '\n';
    out() << "  tables:\n";
    printCounts(info->tableCounts);
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QCoreApplication::setApplicationName(QStringLiteral("PulseLabDB"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.3.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("PulseLab SQLite storage administration (C++/Qt, no console SQL required)."));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption dataRootOption(
        QStringList{QStringLiteral("data-root")},
        QStringLiteral("PulseLab data root (otherwise PULSELAB_DATA_DIR or the application default)."),
        QStringLiteral("directory"));
    parser.addOption(dataRootOption);
    parser.addPositionalArgument(
        QStringLiteral("command"),
        QStringLiteral("init | info | backup [folder] | validate-backup <file> | restore-backup <file> <empty-root>"));
    parser.addPositionalArgument(QStringLiteral("arguments"), QStringLiteral("Command arguments."));
    parser.process(app);
    QStringList arguments = parser.positionalArguments();
    if (arguments.isEmpty()) {
        return failUsage(QStringLiteral("No command was supplied."));
    }
    const QString command = arguments.takeFirst();
    const StorageLocations locations = StorageLocations::fromEnvironment(parser.value(dataRootOption));

    if (command == QStringLiteral("init") && arguments.isEmpty()) {
        return commandInitOrInfo(locations, true);
    }
    if (command == QStringLiteral("info") && arguments.isEmpty()) {
        return commandInitOrInfo(locations, false);
    }
    if (command == QStringLiteral("backup") && arguments.size() <= 1) {
        return commandBackup(locations, arguments.value(0));
    }
    if (command == QStringLiteral("validate-backup") && arguments.size() == 1) {
        return commandValidate(arguments.at(0));
    }
    if (command == QStringLiteral("restore-backup") && arguments.size() == 2) {
        return commandRestore(arguments.at(0), arguments.at(1));
    }
    return failUsage(QStringLiteral("Unknown command or wrong number of arguments."));
}
