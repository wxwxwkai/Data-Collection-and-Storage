#include "storage/backup_service.h"
#include "storage/database.h"
#include "storage/migrations.h"
#include "storage/storage_paths.h"
#include "storage/storage_repository.h"
#include "storage/storage_types.h"
#include "tst_storage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QtTest>

#include <memory>

using namespace pulselab::storage;

namespace {

constexpr qint64 kT0 = 1790000000000LL;

// Keep every disposable database under the project's build tree. Besides making
// the test artifacts easy to find, this avoids depending on a machine's TEMP
// location (which may be restricted by a sandbox or contain non-ASCII text).
// A tiny directory guard is used instead of QTemporaryDir so the suite does not
// depend on QTemporaryDir's native TEMP lookup on locked-down Windows hosts.
class TempDir
{
public:
    TempDir()
    {
        static const QString base = [] {
            const QString path = QDir(QCoreApplication::applicationDirPath())
                                     .absoluteFilePath(QStringLiteral("../../test-work"));
            QDir().mkpath(path);
            return path;
        }();
        for (int attempt = 0; attempt < 8 && m_path.isEmpty(); ++attempt) {
            const QString candidate = QDir(base).filePath(
                QStringLiteral("storage-test-%1").arg(
                    QUuid::createUuid().toString(QUuid::Id128).left(12)));
            if (QDir().mkpath(candidate)) {
                m_path = candidate;
            }
        }
    }

    ~TempDir()
    {
        if (!m_path.isEmpty()) {
            QDir(m_path).removeRecursively();
        }
    }

    bool isValid() const { return !m_path.isEmpty(); }
    QString errorString() const
    {
        return isValid() ? QString() : QStringLiteral("Cannot create a test directory under the build tree.");
    }
    QString path() const { return m_path; }
    QString filePath(const QString &relative) const { return QDir(m_path).filePath(relative); }

private:
    QString m_path;
};

struct Fixture {
    qint64 subjectId = -1;
    qint64 simulatedDeviceId = -1;
    qint64 realDeviceId = -1;
    qint64 configId = -1;
    qint64 ruleId = -1;
    qint64 sessionId = -1;
    QVector<qint64> rawIds;
    QVector<qint64> processedIds;
    QVector<qint64> resultIds;
    qint64 lowAlertId = -1;
    qint64 highAlertId = -1;
};

QString describe(const StorageError &error)
{
    return error.code + QStringLiteral(": ") + error.message;
}

bool makeFixture(Database &database, StorageRepository &repository, Fixture &f, QString *why)
{
    auto fail = [&](const QString &step, const StorageError &error) {
        *why = step + QStringLiteral(": ") + describe(error);
        return false;
    };
    StorageError error;
    Subject subject;
    subject.alias = QStringLiteral("Demo-Subject-A");
    subject.createdAtUtcMs = kT0;
    subject.updatedAtUtcMs = kT0;
    f.subjectId = repository.insertSubject(subject, &error);
    if (f.subjectId < 1) {
        return fail(QStringLiteral("insertSubject"), error);
    }

    Device simulated;
    simulated.deviceCode = QStringLiteral("SIM-PPG-001");
    simulated.displayName = QStringLiteral("Synthetic pulse generator");
    simulated.origin = QStringLiteral("SIMULATED");
    simulated.createdAtUtcMs = kT0;
    simulated.updatedAtUtcMs = kT0;
    f.simulatedDeviceId = repository.insertDevice(simulated, &error);
    if (f.simulatedDeviceId < 1) {
        return fail(QStringLiteral("insertDevice(SIM)"), error);
    }

    Device real = simulated;
    real.deviceCode = QStringLiteral("ESP32-PPG-001");
    real.displayName = QStringLiteral("ESP32 teaching acquisition chain");
    real.origin = QStringLiteral("REAL");
    f.realDeviceId = repository.insertDevice(real, &error);
    if (f.realDeviceId < 1) {
        return fail(QStringLiteral("insertDevice(REAL)"), error);
    }

    ConfigSnapshot config;
    config.versionNo = 1;
    config.createdAtUtcMs = kT0;
    config.samplingRateHz = 100;
    config.filterMethod = QStringLiteral("moving_average");
    config.filterParamsJson = QStringLiteral(R"({"window":5})");
    config.hrWindowMs = 8000;
    config.hrParamsJson = QStringLiteral(R"({"min_bpm":30,"max_bpm":220})");
    config.note = QStringLiteral("storage test snapshot");
    f.configId = repository.insertConfigSnapshot(config, &error);
    if (f.configId < 1) {
        return fail(QStringLiteral("insertConfigSnapshot"), error);
    }

    AlertRule rule;
    rule.versionNo = 1;
    rule.createdAtUtcMs = kT0;
    rule.lowerBpm = 60.0;
    rule.upperBpm = 100.0;
    rule.minDurationMs = 3000;
    rule.cooldownMs = 10000;
    rule.enabled = true;
    rule.note = QStringLiteral("teaching-only test thresholds");
    f.ruleId = repository.insertAlertRule(rule, &error);
    if (f.ruleId < 1) {
        return fail(QStringLiteral("insertAlertRule"), error);
    }

    Session session;
    session.subjectId = f.subjectId;
    session.deviceId = f.simulatedDeviceId;
    session.origin = QStringLiteral("SIMULATED");
    session.inputMode = QStringLiteral("LIVE");
    session.configSnapshotId = f.configId;
    session.algorithmVersion = QStringLiteral("hr-v1");
    session.appVersion = QStringLiteral("0.3.0");
    session.protocolVersion = QStringLiteral("sim-protocol-v1");
    session.sourceRef = QStringLiteral("tst_storage synthetic fixture");
    session.startedAtUtcMs = kT0 + 1000;
    f.sessionId = repository.insertSession(session, &error);
    if (f.sessionId < 1) {
        return fail(QStringLiteral("insertSession"), error);
    }

    QVector<RawSample> raws;
    for (int i = 0; i < 4; ++i) {
        RawSample raw;
        raw.sessionId = f.sessionId;
        raw.sourceSeq = i;
        raw.sampledAtUtcMs = kT0 + 1000 + i * 10;
        raw.deviceTimeRaw = 100 + i;
        raw.receivedAtUtcMs = kT0 + 1100 + i * 10;
        raw.rawAdc = 2048 + i;
        raw.deviceStatusRaw = QStringLiteral("OK");
        raws.append(raw);
    }
    if (!repository.appendRawSamples(f.sessionId, raws, &f.rawIds, &error)) {
        return fail(QStringLiteral("appendRawSamples"), error);
    }
    if (f.rawIds.size() != 4) {
        *why = QStringLiteral("appendRawSamples returned the wrong id count");
        return false;
    }

    QVector<ProcessedSample> processed;
    for (int i = 0; i < 4; ++i) {
        ProcessedSample sample;
        sample.rawSampleId = f.rawIds.at(i);
        sample.filteredValue = 2048.0 + i * 0.25;
        sample.configSnapshotId = f.configId;
        sample.algorithmVersion = session.algorithmVersion;
        sample.computedAtUtcMs = kT0 + 2000 + i * 10;
        processed.append(sample);
    }
    if (!repository.appendProcessedSamples(f.sessionId, processed, &f.processedIds, &error)) {
        return fail(QStringLiteral("appendProcessedSamples"), error);
    }

    ProcessedResult low;
    low.windowStartSampleId = f.rawIds.at(0);
    low.windowEndSampleId = f.rawIds.at(3);
    low.resultStatus = QStringLiteral("OK");
    low.heartRateBpm = 54.5;
    low.qualityScore = 92.5;
    low.qualityGrade = QStringLiteral("GOOD");
    low.qualityReason = QStringLiteral("stable synthetic peaks");
    low.configSnapshotId = f.configId;
    low.algorithmVersion = session.algorithmVersion;
    low.computedAtUtcMs = kT0 + 3000;

    ProcessedResult high = low;
    high.windowStartSampleId = f.rawIds.at(1);
    high.heartRateBpm = 118.0;
    high.qualityScore = 68.5;
    high.qualityGrade = QStringLiteral("FAIR");
    high.qualityReason = QStringLiteral("moderate motion artifact in fixture");
    high.computedAtUtcMs = kT0 + 3100;

    ProcessedResult invalid;
    invalid.windowStartSampleId = f.rawIds.at(2);
    invalid.windowEndSampleId = f.rawIds.at(2);
    invalid.resultStatus = QStringLiteral("INVALID");
    invalid.qualityScore = 12.0;
    invalid.qualityGrade = QStringLiteral("INVALID");
    invalid.qualityReason = QStringLiteral("insufficient peak evidence");
    invalid.resultReason = QStringLiteral("window too short");
    invalid.configSnapshotId = f.configId;
    invalid.algorithmVersion = session.algorithmVersion;
    invalid.computedAtUtcMs = kT0 + 3200;

    if (!repository.appendProcessedResults(f.sessionId, {low, high, invalid}, &f.resultIds, &error)) {
        return fail(QStringLiteral("appendProcessedResults"), error);
    }
    if (f.resultIds.size() != 3) {
        *why = QStringLiteral("appendProcessedResults returned the wrong id count");
        return false;
    }

    Alert lowAlert;
    lowAlert.sessionId = f.sessionId;
    lowAlert.resultId = f.resultIds.at(0);
    lowAlert.ruleId = f.ruleId;
    lowAlert.ruleVersion = rule.versionNo;
    lowAlert.alertKind = QStringLiteral("LOW_BPM");
    lowAlert.thresholdBpm = rule.lowerBpm;
    lowAlert.measuredBpm = *low.heartRateBpm;
    lowAlert.qualityGrade = low.qualityGrade;
    lowAlert.triggeredAtUtcMs = kT0 + 4000;
    f.lowAlertId = repository.insertAlert(lowAlert, &error);
    if (f.lowAlertId < 1) {
        return fail(QStringLiteral("insertAlert(LOW_BPM)"), error);
    }
    Alert highAlert = lowAlert;
    highAlert.resultId = f.resultIds.at(1);
    highAlert.alertKind = QStringLiteral("HIGH_BPM");
    highAlert.thresholdBpm = rule.upperBpm;
    highAlert.measuredBpm = *high.heartRateBpm;
    highAlert.qualityGrade = high.qualityGrade;
    highAlert.triggeredAtUtcMs = kT0 + 4500;
    f.highAlertId = repository.insertAlert(highAlert, &error);
    if (f.highAlertId < 1) {
        return fail(QStringLiteral("insertAlert(HIGH_BPM)"), error);
    }

    AlertAck ack;
    ack.alertId = f.lowAlertId;
    ack.acknowledgedBy = QStringLiteral("teacher-demo");
    ack.acknowledgedAtUtcMs = kT0 + 5000;
    ack.note = QStringLiteral("reviewed by the teaching operator");
    if (repository.acknowledgeAlert(ack, &error) < 1) {
        return fail(QStringLiteral("acknowledgeAlert"), error);
    }

    AcquisitionGap gap;
    gap.sessionId = f.sessionId;
    gap.afterSampleId = f.rawIds.at(3);
    gap.missingFromSeq = 4;
    gap.missingToSeq = 6;
    gap.startedAtUtcMs = kT0 + 2800;
    gap.endedAtUtcMs = kT0 + 3000;
    gap.kind = QStringLiteral("SEQ_GAP");
    gap.detail = QStringLiteral("simulated dropped packets");
    if (repository.insertAcquisitionGap(gap, &error) < 1) {
        return fail(QStringLiteral("insertAcquisitionGap"), error);
    }

    CalibrationRecord calibration;
    calibration.deviceId = f.realDeviceId;
    calibration.operatorLabel = QStringLiteral("lab-operator");
    calibration.startedAtUtcMs = kT0 + 100;
    calibration.finishedAtUtcMs = kT0 + 200;
    calibration.outcomeCode = QStringLiteral("PASS");
    calibration.protocolVersion = QStringLiteral("cal-v1");
    calibration.firmwareVersion = QStringLiteral("fixture-0.1");
    calibration.parametersJson = QStringLiteral(R"({"reference_bpm":60})");
    calibration.note = QStringLiteral("repository lifecycle record only");
    if (repository.insertCalibrationRecord(calibration, &error) < 1) {
        return fail(QStringLiteral("insertCalibrationRecord"), error);
    }

    ExportRecord report;
    report.createdAtUtcMs = kT0 + 9000;
    report.format = QStringLiteral("CSV");
    report.status = QStringLiteral("SUCCESS");
    report.timeBasis = QStringLiteral("RECEIVED");
    report.timeStartUtcMs = kT0;
    report.timeEndUtcMs = kT0 + 100000;
    report.originFilter = QStringLiteral("SIMULATED");
    report.filtersJson = QStringLiteral(R"({"subject":"Demo-Subject-A"})");
    report.displayTimezoneId = QStringLiteral("Asia/Shanghai");
    report.outputDisplayName = QStringLiteral("fixture-report.csv");
    if (repository.insertExportRecord(report, &error) < 1) {
        return fail(QStringLiteral("insertExportRecord"), error);
    }
    return true;
}

QVector<RawSample> rawBatch(qint64 sessionId, qint64 firstSequence, qint64 count)
{
    QVector<RawSample> samples;
    for (qint64 i = 0; i < count; ++i) {
        RawSample raw;
        raw.sessionId = sessionId;
        raw.sourceSeq = firstSequence + i;
        raw.sampledAtUtcMs = kT0 + 10000 + i * 10;
        raw.receivedAtUtcMs = kT0 + 10100 + i * 10;
        raw.rawAdc = 2100 + i;
        raw.deviceStatusRaw = QStringLiteral("OK");
        samples.append(raw);
    }
    return samples;
}

bool explainUses(const QSqlDatabase &database, const QString &sql, const QString &indexName)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("EXPLAIN QUERY PLAN ") + sql)) {
        qWarning() << query.lastError().text();
        return false;
    }
    QStringList details;
    while (query.next()) {
        details.append(query.value(3).toString());
    }
    const QString combined = details.join(QLatin1Char('\n'));
    qInfo().noquote() << "PLAN" << combined;
    return combined.contains(indexName, Qt::CaseInsensitive) && !combined.contains(QStringLiteral("SCAN "), Qt::CaseInsensitive);
}

} // namespace

void StorageTest::migrationIsAtomicAndRepeatable()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    QCOMPARE(migrationCatalog().size(), 6);
    QCOMPARE(migrationCatalog().first().statements.size(), 63);
    QCOMPARE(migrationCatalog().at(1).version, 2);
    QCOMPARE(migrationCatalog().at(2).version, 3);
    QCOMPARE(migrationCatalog().at(3).version, 4);
    QCOMPARE(migrationCatalog().at(1).name, QStringLiteral("local_accounts"));
    QCOMPARE(migrationCatalog().at(1).statements.size(), 1);
    QCOMPARE(migrationCatalog().at(3).name, QStringLiteral("subject_directory_update"));
    QCOMPARE(migrationCatalog().at(3).statements.size(), 2);

    StorageError error;
    const StorageLocations locations = StorageLocations::fromEnvironment(temp.filePath(QStringLiteral("fresh/root")));
    std::unique_ptr<Database> database = Database::open(locations, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    QVERIFY(!error.isError());
    QVERIFY(QFileInfo::exists(locations.databasePath));
    QVERIFY(QFileInfo(locations.backupDir).isDir());
    QVERIFY(QFileInfo(locations.exportDir).isDir());
    QVERIFY(QFileInfo(locations.attachmentDir).isDir());
    QCOMPARE(database->schemaVersion(&error), 6);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    QVERIFY(!database->inTransaction());

    QSqlQuery tables(database->connection());
    QVERIFY(tables.exec(QStringLiteral(
        "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")));
    QVERIFY(tables.next());
    QCOMPARE(tables.value(0).toInt(), 18);
    tables.finish();
    QSqlQuery indexes(database->connection());
    QVERIFY(indexes.exec(QStringLiteral(
        "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND sql IS NOT NULL")));
    QVERIFY(indexes.next());
    QCOMPARE(indexes.value(0).toInt(), 19);
    indexes.finish();
    QSqlQuery triggers(database->connection());
    QVERIFY(triggers.exec(QStringLiteral("SELECT COUNT(*) FROM sqlite_master WHERE type='trigger'")));
    QVERIFY(triggers.next());
    QCOMPARE(triggers.value(0).toInt(), 34);
    triggers.finish();

    // Calling the migrator again is a no-op: no duplicate history and no rewrite.
    MigrationReport repeat = applyMigrations(database->connection(), &error);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    QCOMPARE(repeat.initialVersion, 6);
    QCOMPARE(repeat.finalVersion, 6);
    QCOMPARE(repeat.appliedCount, 0);
    QSqlQuery history(database->connection());
    QVERIFY(history.exec(QStringLiteral(
        "SELECT version, name, checksum FROM schema_migrations ORDER BY version")));
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(), 1);
    QCOMPARE(history.value(1).toString(), QStringLiteral("initial_schema"));
    QCOMPARE(history.value(2).toString().size(), 64);
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(), 2);
    QCOMPARE(history.value(1).toString(), QStringLiteral("local_accounts"));
    QCOMPARE(history.value(2).toString().size(), 64);
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(), 3);
    QCOMPARE(history.value(1).toString(), QStringLiteral("account_profile"));
    QCOMPARE(history.value(2).toString().size(), 64);
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(), 4);
    QCOMPARE(history.value(1).toString(), QStringLiteral("subject_directory_update"));
    QCOMPARE(history.value(2).toString().size(), 64);
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(),5);
    QCOMPARE(history.value(1).toString(),QStringLiteral("board_measurements"));
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(),6);
    QCOMPARE(history.value(1).toString(),QStringLiteral("account_subject_health"));
    QCOMPARE(history.value(2).toString().size(),64);
    QVERIFY(!history.next());
    history.finish();

    // 用真实的旧版结构验证升级前一致性快照：v4→v6 与 v5→v6 各保留独立备份。
    const auto verifyUpgradeBackup = [&](int priorVersion, const QString &pattern) {
        const QString label = QStringLiteral("upgrade-from-v%1").arg(priorVersion);
        const StorageLocations priorLocations =
            StorageLocations::fromEnvironment(temp.filePath(label));
        QVERIFY(QDir().mkpath(QFileInfo(priorLocations.databasePath).absolutePath()));
        const QString connectionName = QStringLiteral("tst_legacy_v%1").arg(priorVersion);
        {
            QSqlDatabase legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            legacy.setDatabaseName(priorLocations.databasePath);
            QVERIFY(legacy.open());
            StorageError oldError;
            const MigrationReport oldReport = applyMigrations(legacy, &oldError, priorVersion);
            QVERIFY2(!oldError.isError(), qPrintable(describe(oldError)));
            QCOMPARE(oldReport.finalVersion, priorVersion);
            QSqlQuery seed(legacy);
            QVERIFY(seed.exec(QStringLiteral(
                "INSERT INTO subjects(id,alias,is_active,created_at_utc_ms,updated_at_utc_ms) "
                "VALUES(1,'升级验证',1,1,1)")));
            // 旧数据中可能已存在同名的教学档案；升级不能误绑定它，也不能失败。
            QVERIFY(seed.exec(QStringLiteral(
                "INSERT INTO subjects(alias,is_active,created_at_utc_ms,updated_at_utc_ms) "
                "VALUES('用户000007',1,1,1)")));
            seed.prepare(QStringLiteral(
                "INSERT INTO app_users(id,login_id,role,password_salt,password_hash,"
                "kdf_algorithm,kdf_iterations,is_active,created_at_utc_ms,updated_at_utc_ms) "
                "VALUES(7,'legacy_user','USER',?,?, 'PBKDF2-HMAC-SHA256',100000,1,1,1)"));
            seed.addBindValue(QByteArray(16, '\0'));
            seed.addBindValue(QByteArray(32, '\0'));
            QVERIFY(seed.exec());
            seed.finish();
            legacy.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        error = StorageError{};
        std::unique_ptr<Database> upgraded = Database::open(priorLocations, &error);
        QVERIFY2(upgraded != nullptr, qPrintable(describe(error)));
        QCOMPARE(upgraded->schemaVersion(&error), 6);
        const auto copies = QDir(priorLocations.backupDir).entryList({pattern}, QDir::Files);
        QCOMPARE(copies.size(), 1);
        QSqlQuery check(upgraded->connection());
        check.prepare(QStringLiteral("ATTACH DATABASE ? AS prior"));
        check.addBindValue(QDir(priorLocations.backupDir).filePath(copies.first()));
        QVERIFY(check.exec());
        QVERIFY(check.exec(QStringLiteral("SELECT max(version) FROM prior.schema_migrations"))
                && check.next());
        QCOMPARE(check.value(0).toInt(), priorVersion);
        QVERIFY(check.exec(QStringLiteral("SELECT count(*) FROM subjects WHERE alias='升级验证'"))
                && check.next());
        QCOMPARE(check.value(0).toInt(), 1);
        QVERIFY(check.exec(QStringLiteral(
                    "SELECT s.alias,s.account_owned FROM app_users a "
                    "JOIN subjects s ON s.id=a.subject_id WHERE a.login_id='legacy_user'"))
                && check.next());
        QCOMPARE(check.value(0).toString(), QStringLiteral("用户000007-1"));
        QCOMPARE(check.value(1).toInt(), 1);
        QVERIFY(check.exec(QStringLiteral(
                    "SELECT count(*) FROM subjects WHERE alias='用户000007' AND account_owned=0"))
                && check.next());
        QCOMPARE(check.value(0).toInt(), 1);
        check.finish();
        QVERIFY(check.exec(QStringLiteral("DETACH DATABASE prior")));
    };
    verifyUpgradeBackup(4, QStringLiteral("before-board-v5-*.sqlite3"));
    verifyUpgradeBackup(5, QStringLiteral("before-account-health-v6-*.sqlite3"));

    QSqlQuery tamper(database->connection());
    QVERIFY(tamper.exec(QStringLiteral("UPDATE schema_migrations SET checksum='bad'")));
    int version = -1;
    error = StorageError{};
    QVERIFY(!verifyMigrationHistory(database->connection(), &version, &error));
    QCOMPARE(error.code, QStringLiteral("SCHEMA_CHECKSUM_MISMATCH"));
}

void StorageTest::pathsPragmasAndIndexes()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const QString root = temp.filePath(QStringLiteral("chosen-root"));
    const StorageLocations locations = StorageLocations::fromEnvironment(root);
    QCOMPARE(locations.rootDir, QDir::cleanPath(QDir(root).absolutePath()));
    QCOMPARE(locations.databasePath, QDir(locations.rootDir).filePath(QStringLiteral("db/pulselab.sqlite3")));
    QVERIFY(locations.backupDir.startsWith(locations.rootDir));
    QVERIFY(locations.exportDir.startsWith(locations.rootDir));
    QVERIFY(locations.attachmentDir.startsWith(locations.rootDir));
    QVERIFY(QDir::isAbsolutePath(defaultDataRoot()));

    const std::unique_ptr<Database> database = Database::open(locations, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    const QSqlDatabase connection = database->connection();
    QCOMPARE(connection.driverName(), QStringLiteral("QSQLITE"));
    auto pragmaInt = [&](const QString &name, int *value) {
        QSqlQuery query(connection);
        if (!query.exec(QStringLiteral("PRAGMA %1").arg(name)) || !query.next()) {
            return false;
        }
        *value = query.value(0).toInt();
        return true;
    };
    int value = 0;
    QVERIFY(pragmaInt(QStringLiteral("foreign_keys"), &value));
    QCOMPARE(value, 1);
    QVERIFY(pragmaInt(QStringLiteral("synchronous"), &value));
    QCOMPARE(value, 2); // FULL
    QSqlQuery journal(connection);
    QVERIFY(journal.exec(QStringLiteral("PRAGMA journal_mode")) && journal.next());
    QCOMPARE(journal.value(0).toString().toLower(), QStringLiteral("wal"));

    QVERIFY(explainUses(connection,
        QStringLiteral("SELECT * FROM raw_samples WHERE session_id=1 AND received_at_utc_ms>=0 "
                       "AND received_at_utc_ms<9999999999999 ORDER BY received_at_utc_ms, id"),
        QStringLiteral("idx_raw_samples_session_received")));
    QVERIFY(explainUses(connection,
        QStringLiteral("SELECT * FROM processed_results WHERE session_id=1 AND computed_at_utc_ms>=0 "
                       "AND computed_at_utc_ms<9999999999999 ORDER BY computed_at_utc_ms, id"),
        QStringLiteral("idx_processed_results_session_computed")));
    QVERIFY(explainUses(connection,
        QStringLiteral("SELECT * FROM alerts WHERE session_id=1 AND triggered_at_utc_ms>=0 "
                       "AND triggered_at_utc_ms<9999999999999 ORDER BY triggered_at_utc_ms, id"),
        QStringLiteral("idx_alerts_session_triggered")));
}

void StorageTest::repositoryRoundTripAndQueries()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(StorageLocations::fromRoot(temp.path()), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    StorageRepository repository(*database);
    Fixture f;
    QString why;
    QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));

    const std::optional<Subject> subject = repository.subject(f.subjectId, &error);
    QVERIFY(subject.has_value());
    QCOMPARE(subject->alias, QStringLiteral("Demo-Subject-A"));
    QVERIFY(subject->isActive);
    const std::optional<Device> simulated = repository.device(f.simulatedDeviceId, &error);
    const std::optional<Device> real = repository.device(f.realDeviceId, &error);
    QVERIFY(simulated && real);
    QCOMPARE(simulated->origin, QStringLiteral("SIMULATED"));
    QCOMPARE(real->origin, QStringLiteral("REAL"));
    QCOMPARE(repository.latestConfigSnapshot(&error)->versionNo, 1);
    QCOMPARE(repository.latestAlertRule(&error)->upperBpm, 100.0);

    const std::optional<Session> running = repository.session(f.sessionId, &error);
    QVERIFY(running.has_value());
    QCOMPARE(running->status, QStringLiteral("RUNNING"));
    QVERIFY(!running->endedAtUtcMs.has_value());
    QCOMPARE(running->origin, QStringLiteral("SIMULATED"));

    const QVector<RawSample> allRaw = repository.rawSamples(f.sessionId, std::nullopt, std::nullopt, &error);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    QCOMPARE(allRaw.size(), 4);
    QCOMPARE(allRaw.first().rawAdc, qint64(2048));
    QCOMPARE(allRaw.last().sourceSeq.value_or(-1), qint64(3));
    QCOMPARE(allRaw.at(0).sampledAtUtcMs.value_or(-1), kT0 + 1000);
    const QVector<RawSample> window = repository.rawSamples(
        f.sessionId, kT0 + 1110, kT0 + 1130, &error);
    QCOMPARE(window.size(), 2); // half-open [from, to)
    QCOMPARE(window.first().sourceSeq.value_or(-1), qint64(1));
    QCOMPARE(window.last().sourceSeq.value_or(-1), qint64(2));

    const QVector<AcquisitionGap> gaps = repository.acquisitionGaps(f.sessionId, &error);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().kind, QStringLiteral("SEQ_GAP"));
    QCOMPARE(gaps.first().endedAtUtcMs.value_or(-1), kT0 + 3000);

    const QVector<ProcessedSample> filtered = repository.processedSamples(f.sessionId, &error);
    QCOMPARE(filtered.size(), 4);
    QCOMPARE(filtered.first().rawSampleId, f.rawIds.first());
    QCOMPARE(filtered.first().filteredValue, 2048.0);

    const QVector<ProcessedResult> results = repository.processedResults(
        f.sessionId, std::nullopt, std::nullopt, &error);
    QCOMPARE(results.size(), 3);
    const std::optional<ProcessedResult> low = repository.processedResult(f.resultIds.at(0), &error);
    QVERIFY(low.has_value());
    QCOMPARE(low->resultStatus, QStringLiteral("OK"));
    QCOMPARE(low->heartRateBpm.value_or(-1), 54.5);
    QCOMPARE(low->qualityGrade, QStringLiteral("GOOD"));
    const std::optional<ProcessedResult> invalid = repository.processedResult(f.resultIds.at(2), &error);
    QVERIFY(invalid && !invalid->heartRateBpm.has_value());
    QCOMPARE(invalid->qualityGrade, QStringLiteral("INVALID"));
    QCOMPARE(invalid->resultReason, QStringLiteral("window too short"));
    const QVector<ProcessedResult> timeWindow = repository.processedResults(
        f.sessionId, kT0 + 3000, kT0 + 3200, &error);
    QCOMPARE(timeWindow.size(), 2);
    QCOMPARE(timeWindow.first().id, f.resultIds.at(0));
    QCOMPARE(repository.processedResults(f.sessionId, kT0 + 3200, kT0 + 3300, &error).size(), 1);

    const QVector<AlertWithAck> alerts = repository.alerts({}, &error);
    QCOMPARE(alerts.size(), 2);
    QCOMPARE(alerts.first().alert.id, f.lowAlertId);
    QVERIFY(alerts.first().acknowledgement.has_value());
    QCOMPARE(alerts.first().acknowledgement->acknowledgedBy, QStringLiteral("teacher-demo"));
    QVERIFY(!alerts.last().acknowledgement.has_value());

    AlertQuery filter;
    filter.sessionId = f.sessionId;
    filter.fromUtcMs = kT0 + 4000;
    filter.toUtcMs = kT0 + 4500;
    filter.status = AlertStatusFilter::Acknowledged;
    const QVector<AlertWithAck> ackedInRange = repository.alerts(filter, &error);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    QCOMPARE(ackedInRange.size(), 1);
    QCOMPARE(ackedInRange.first().alert.alertKind, QStringLiteral("LOW_BPM"));
    filter.status = AlertStatusFilter::Unacknowledged;
    QCOMPARE(repository.alerts(filter, &error).size(), 0);
    filter.fromUtcMs.reset();
    filter.toUtcMs.reset();
    QCOMPARE(repository.alerts(filter, &error).size(), 1);
    QCOMPARE(repository.alerts(filter, &error).first().alert.alertKind, QStringLiteral("HIGH_BPM"));

    const QVector<CalibrationRecord> calibration = repository.calibrationRecords(f.realDeviceId, &error);
    QCOMPARE(calibration.size(), 1);
    QCOMPARE(calibration.first().outcomeCode, QStringLiteral("PASS"));
    QCOMPARE(calibration.first().finishedAtUtcMs.value_or(-1), kT0 + 200);
    QCOMPARE(repository.calibrationRecords(f.simulatedDeviceId, &error).size(), 0);

    const QVector<ExportRecord> exports = repository.exportRecords(&error);
    QCOMPARE(exports.size(), 1);
    QCOMPARE(exports.first().format, QStringLiteral("CSV"));
    QCOMPARE(exports.first().originFilter, QStringLiteral("SIMULATED"));
    QCOMPARE(exports.first().timeEndUtcMs - exports.first().timeStartUtcMs, qint64(100000));

    QVERIFY(repository.setSubjectActive(f.subjectId, false, kT0 + 11000, &error));
    QCOMPARE(repository.subject(f.subjectId, &error)->isActive, false);
    QVERIFY(repository.setDeviceActive(f.simulatedDeviceId, false, kT0 + 11000, &error));
    QCOMPARE(repository.device(f.simulatedDeviceId, &error)->isActive, false);
    QVERIFY2(repository.finishSession(f.sessionId, QStringLiteral("COMPLETED"), kT0 + 12000, &error), qPrintable(describe(error)));
    QCOMPARE(repository.session(f.sessionId, &error)->status, QStringLiteral("COMPLETED"));
    QCOMPARE(repository.session(f.sessionId, &error)->endedAtUtcMs.value_or(-1), kT0 + 12000);
    // A finalized session cannot be finalized again and accepts no more raw rows.
    QVERIFY(!repository.finishSession(f.sessionId, QStringLiteral("ABORTED"), kT0 + 13000, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    QVERIFY(!repository.appendRawSamples(f.sessionId, rawBatch(f.sessionId, 50, 1), nullptr, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    QCOMPARE(repository.rawSamples(f.sessionId, std::nullopt, std::nullopt, &error).size(), 4);
    // INVALID/APPROVED are not terminal statuses in the contract.
    QVERIFY(!repository.finishSession(f.sessionId, QStringLiteral("PAUSED"), kT0 + 13000, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
}

void StorageTest::constraintsRejectInvalidFacts()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(StorageLocations::fromRoot(temp.path()), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    StorageRepository repository(*database);
    Fixture f;
    QString why;
    QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));

    auto expectConstraint = [&](bool ok, const char *label) {
        QVERIFY2(!ok, label);
        if (error.code != QStringLiteral("DB_CONSTRAINT")) {
            qWarning() << label << error.code << error.message;
        }
        QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    };
    auto expectInsertConstraint = [&](qint64 insertedId, const char *label) {
        expectConstraint(insertedId >= 0, label);
    };
    auto newSubject = [&]() {
        Subject s;
        s.alias = QStringLiteral("  padded  ");
        s.createdAtUtcMs = kT0;
        s.updatedAtUtcMs = kT0;
        return s;
    };
    Subject badSubject = newSubject();
    expectInsertConstraint(repository.insertSubject(badSubject, &error), "padded alias");

    Subject duplicate;
    duplicate.alias = QStringLiteral("demo-subject-a");
    duplicate.createdAtUtcMs = kT0;
    duplicate.updatedAtUtcMs = kT0;
    expectInsertConstraint(repository.insertSubject(duplicate, &error), "case-insensitive alias duplicate");

    Device badSim = *repository.device(f.simulatedDeviceId, &error);
    badSim.id = -1;
    badSim.deviceCode = QStringLiteral("ESP32-NO-SIM-PREFIX");
    badSim.origin = QStringLiteral("SIMULATED");
    expectInsertConstraint(repository.insertDevice(badSim, &error), "SIM prefix required");
    Device badOrigin = *repository.device(f.realDeviceId, &error);
    badOrigin.id = -1;
    badOrigin.deviceCode = QStringLiteral("SIM-MISLABELED-REAL");
    badOrigin.origin = QStringLiteral("REAL");
    expectInsertConstraint(repository.insertDevice(badOrigin, &error), "REAL must not use SIM-");
    Device badEnum = *repository.device(f.realDeviceId, &error);
    badEnum.id = -1;
    badEnum.deviceCode = QStringLiteral("OTHER-DEV-001");
    badEnum.origin = QStringLiteral("DEMO");
    expectInsertConstraint(repository.insertDevice(badEnum, &error), "origin enum");

    ConfigSnapshot badConfig = *repository.latestConfigSnapshot(&error);
    badConfig.id = -1;
    badConfig.versionNo = 2;
    badConfig.filterParamsJson = QStringLiteral("[1,2,3]"); // valid JSON, wrong type
    expectInsertConstraint(repository.insertConfigSnapshot(badConfig, &error), "filter params must be object");
    badConfig.versionNo = 3;
    badConfig.filterParamsJson = QStringLiteral("{broken");
    expectInsertConstraint(repository.insertConfigSnapshot(badConfig, &error), "invalid JSON");
    badConfig.versionNo = 1;
    badConfig.filterParamsJson = QStringLiteral("{}");
    expectInsertConstraint(repository.insertConfigSnapshot(badConfig, &error), "duplicate config version");

    AlertRule badRule = *repository.latestAlertRule(&error);
    badRule.id = -1;
    badRule.versionNo = 2;
    badRule.upperBpm = badRule.lowerBpm;
    expectInsertConstraint(repository.insertAlertRule(badRule, &error), "upper must exceed lower");
    badRule.versionNo = 1;
    badRule.upperBpm = 120.0;
    expectInsertConstraint(repository.insertAlertRule(badRule, &error), "duplicate rule version");

    Session base = *repository.session(f.sessionId, &error);
    Session mismatch = base;
    mismatch.id = -1;
    mismatch.deviceId = f.realDeviceId;
    expectInsertConstraint(repository.insertSession(mismatch, &error), "session origin/device mismatch");
    Session badStart = base;
    badStart.id = -1;
    badStart.status = QStringLiteral("COMPLETED");
    badStart.endedAtUtcMs = kT0 + 9000;
    expectInsertConstraint(repository.insertSession(badStart, &error), "must begin RUNNING");
    Session missingParent = base;
    missingParent.id = -1;
    missingParent.subjectId = 99999;
    expectInsertConstraint(repository.insertSession(missingParent, &error), "foreign key");
    // A real-device session must still be created with a real device; no calibration gate in this fixture layer.
    Session realBase = base;
    realBase.id = -1;
    realBase.deviceId = f.realDeviceId;
    realBase.origin = QStringLiteral("REAL");
    realBase.inputMode = QStringLiteral("REPLAY");
    realBase.sourceRef = QStringLiteral("real-device fixture row");
    QVERIFY(repository.insertSession(realBase, &error) > 0);

    ProcessedResult badResult = *repository.processedResult(f.resultIds.at(0), &error);
    badResult.id = -1;
    badResult.windowStartSampleId = f.rawIds.at(0);
    badResult.windowEndSampleId = f.rawIds.at(2);
    badResult.resultStatus = QStringLiteral("OK");
    badResult.heartRateBpm.reset();
    expectConstraint(repository.appendProcessedResults(f.sessionId, {badResult}, nullptr, &error), "OK result requires HR");
    badResult.resultStatus = QStringLiteral("INVALID");
    badResult.qualityGrade = QStringLiteral("INVALID");
    badResult.heartRateBpm = 72.0;
    expectConstraint(repository.appendProcessedResults(f.sessionId, {badResult}, nullptr, &error), "INVALID result forbids HR");
    badResult.heartRateBpm.reset();
    badResult.qualityGrade = QStringLiteral("GOOD");
    expectConstraint(repository.appendProcessedResults(f.sessionId, {badResult}, nullptr, &error), "INVALID grade required");

    ProcessedSample badProcessed;
    badProcessed.rawSampleId = f.rawIds.at(0);
    badProcessed.filteredValue = 1.0;
    badProcessed.configSnapshotId = f.configId;
    badProcessed.algorithmVersion = QStringLiteral("hr-v1");
    badProcessed.computedAtUtcMs = kT0 + 5000;
    expectConstraint(repository.appendProcessedSamples(f.sessionId, {badProcessed}, nullptr, &error), "raw unique / lineage");

    RawSample badRaw = rawBatch(f.sessionId, 0, 1).first();
    expectConstraint(repository.appendRawSamples(f.sessionId, {badRaw}, nullptr, &error), "duplicate source_seq");

    Alert badAlert;
    badAlert.sessionId = f.sessionId;
    badAlert.resultId = f.resultIds.at(2); // INVALID result
    badAlert.ruleId = f.ruleId;
    badAlert.ruleVersion = 1;
    badAlert.alertKind = QStringLiteral("LOW_BPM");
    badAlert.thresholdBpm = 60.0;
    badAlert.measuredBpm = 40.0;
    badAlert.qualityGrade = QStringLiteral("POOR");
    badAlert.triggeredAtUtcMs = kT0 + 5000;
    expectInsertConstraint(repository.insertAlert(badAlert, &error), "alert cannot use invalid result");
    Alert wrongThreshold;
    wrongThreshold.resultId = f.resultIds.at(0);
    wrongThreshold.sessionId = f.sessionId;
    wrongThreshold.ruleId = f.ruleId;
    wrongThreshold.ruleVersion = 1;
    wrongThreshold.alertKind = QStringLiteral("HIGH_BPM");
    wrongThreshold.thresholdBpm = 100.0;
    wrongThreshold.measuredBpm = 54.5;
    wrongThreshold.qualityGrade = QStringLiteral("GOOD");
    wrongThreshold.triggeredAtUtcMs = kT0 + 5100;
    expectInsertConstraint(repository.insertAlert(wrongThreshold, &error), "alert kind/threshold must match rule");

    AlertAck early;
    early.alertId = f.lowAlertId;
    early.acknowledgedBy = QStringLiteral("teacher-demo");
    early.acknowledgedAtUtcMs = kT0 + 3999;
    expectInsertConstraint(repository.acknowledgeAlert(early, &error), "ack predates alert");
    AlertAck duplicateAck;
    duplicateAck.alertId = f.lowAlertId;
    duplicateAck.acknowledgedBy = QStringLiteral("teacher-demo");
    duplicateAck.acknowledgedAtUtcMs = kT0 + 6000;
    expectInsertConstraint(repository.acknowledgeAlert(duplicateAck, &error), "one acknowledgement per alert");

    CalibrationRecord calibration;
    calibration.deviceId = f.simulatedDeviceId;
    calibration.operatorLabel = QStringLiteral("lab-operator");
    calibration.startedAtUtcMs = kT0 + 100;
    expectInsertConstraint(repository.insertCalibrationRecord(calibration, &error), "SIM device cannot calibrate");

    ExportRecord badExport;
    badExport.createdAtUtcMs = kT0 + 9000;
    badExport.format = QStringLiteral("XLSX");
    badExport.status = QStringLiteral("SUCCESS");
    badExport.timeBasis = QStringLiteral("RECEIVED");
    badExport.timeStartUtcMs = kT0;
    badExport.timeEndUtcMs = kT0 + 1000;
    badExport.displayTimezoneId = QStringLiteral("UTC");
    expectInsertConstraint(repository.insertExportRecord(badExport, &error), "export format enum");
    badExport.format = QStringLiteral("PDF");
    badExport.timeStartUtcMs = kT0 + 1000;
    badExport.timeEndUtcMs = kT0 + 1000;
    expectInsertConstraint(repository.insertExportRecord(badExport, &error), "export end must exceed start");

    // Failed single-row and batch operations must not disturb the committed fixture.
    QCOMPARE(repository.subject(f.subjectId, &error)->alias, QStringLiteral("Demo-Subject-A"));
    QCOMPARE(repository.rawSamples(f.sessionId, std::nullopt, std::nullopt, &error).size(), 4);
    QCOMPARE(repository.processedResults(f.sessionId, std::nullopt, std::nullopt, &error).size(), 3);
    QCOMPARE(repository.alerts({}, &error).size(), 2);

    // A caller-level transaction is explicit and rolls back all of its work.
    QVERIFY(database->beginImmediate(&error));
    QVERIFY(database->inTransaction());
    QSqlQuery manual(database->connection());
    QVERIFY(manual.exec(QStringLiteral(
        "INSERT INTO subjects(alias,is_active,created_at_utc_ms,updated_at_utc_ms) VALUES('Rollback-Me',1,1,1)")));
    manual.finish();
    QVERIFY(!database->beginImmediate(&error));
    QCOMPARE(error.code, QStringLiteral("TX_ACTIVE"));
    database->rollback();
    QVERIFY(!database->inTransaction());
    QSqlQuery count(database->connection());
    QVERIFY(count.exec(QStringLiteral("SELECT COUNT(*) FROM subjects WHERE alias='Rollback-Me'")));
    QVERIFY(count.next());
    QCOMPARE(count.value(0).toInt(), 0);
}

void StorageTest::batchesRollbackWithoutPartialRows()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(StorageLocations::fromRoot(temp.path()), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    StorageRepository repository(*database);
    Fixture f;
    QString why;
    QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));

    QVector<qint64> ids = {777, 778}; // stale caller values must not survive a failure
    QVector<RawSample> badRaws = rawBatch(f.sessionId, 10, 1);
    badRaws.append(rawBatch(f.sessionId, 10, 1).first()); // first row valid, second duplicate
    QVERIFY(!repository.appendRawSamples(f.sessionId, badRaws, &ids, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    QVERIFY(ids.isEmpty());
    QCOMPARE(repository.rawSamples(f.sessionId, std::nullopt, std::nullopt, &error).size(), 4);

    QVector<qint64> moreIds;
    QVERIFY2(repository.appendRawSamples(f.sessionId, rawBatch(f.sessionId, 10, 2), &moreIds, &error),
             qPrintable(describe(error)));
    QCOMPARE(moreIds.size(), 2);

    QVector<ProcessedSample> processed;
    for (qint64 rawId : moreIds) {
        ProcessedSample sample;
        sample.rawSampleId = rawId;
        sample.filteredValue = 2100.5;
        sample.configSnapshotId = f.configId;
        sample.algorithmVersion = QStringLiteral("hr-v1");
        sample.computedAtUtcMs = kT0 + 6000;
        processed.append(sample);
    }
    processed.append(processed.first()); // valid first row, duplicate raw_sample_id second
    ids = {777, 778};
    QVERIFY(!repository.appendProcessedSamples(f.sessionId, processed, &ids, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    QVERIFY(ids.isEmpty());
    QCOMPARE(repository.processedSamples(f.sessionId, &error).size(), 4);

    QVector<ProcessedResult> results;
    ProcessedResult valid;
    valid.windowStartSampleId = f.rawIds.at(0);
    valid.windowEndSampleId = f.rawIds.at(2); // new window signature, valid row
    valid.resultStatus = QStringLiteral("OK");
    valid.heartRateBpm = 78.0;
    valid.qualityScore = 81.0;
    valid.qualityGrade = QStringLiteral("FAIR");
    valid.configSnapshotId = f.configId;
    valid.algorithmVersion = QStringLiteral("hr-v1");
    valid.computedAtUtcMs = kT0 + 7000;
    results.append(valid);
    ProcessedResult invalid = valid;
    invalid.windowStartSampleId = f.rawIds.at(1);
    invalid.resultStatus = QStringLiteral("INVALID");
    invalid.qualityGrade = QStringLiteral("INVALID");
    results.append(invalid); // deliberately retains heart rate -> CHECK failure
    ids = {777, 778};
    QVERIFY(!repository.appendProcessedResults(f.sessionId, results, &ids, &error));
    QCOMPARE(error.code, QStringLiteral("DB_CONSTRAINT"));
    QVERIFY(ids.isEmpty());
    QCOMPARE(repository.processedResults(f.sessionId, std::nullopt, std::nullopt, &error).size(), 3);

    // The failed multi-row attempts were fully undone; a corrected single append works.
    QVector<qint64> fixedIds;
    QVERIFY2(repository.appendProcessedSamples(f.sessionId, {processed.first()}, &fixedIds, &error),
             qPrintable(describe(error)));
    QCOMPARE(fixedIds.size(), 1);
    QCOMPARE(repository.processedSamples(f.sessionId, &error).size(), 5);
    QVERIFY(repository.appendProcessedResults(f.sessionId, {valid}, &fixedIds, &error));
    QCOMPARE(fixedIds.size(), 1);
    QCOMPARE(repository.processedResults(f.sessionId, std::nullopt, std::nullopt, &error).size(), 4);
    QCOMPARE(repository.rawSamples(f.sessionId, std::nullopt, std::nullopt, &error).size(), 6);
}

void StorageTest::alertsAndAcknowledgementsAreAppendOnly()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(StorageLocations::fromRoot(temp.path()), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    StorageRepository repository(*database);
    Fixture f;
    QString why;
    QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));
    const Alert before = *repository.alert(f.lowAlertId, &error);
    const AlertAck ackBefore = *repository.alertAck(f.lowAlertId, &error);
    QSqlQuery direct(database->connection());
    QVERIFY(!direct.exec(QStringLiteral("DELETE FROM alerts WHERE id=%1").arg(f.highAlertId)));
    QVERIFY(!direct.exec(QStringLiteral("UPDATE alerts SET threshold_bpm=101 WHERE id=%1").arg(f.highAlertId)));
    QVERIFY(!direct.exec(QStringLiteral("UPDATE alert_acks SET note='overwritten' WHERE alert_id=%1").arg(f.lowAlertId)));
    QVERIFY(!direct.exec(QStringLiteral("DELETE FROM alert_acks WHERE alert_id=%1").arg(f.lowAlertId)));
    // Even a privileged raw SQL acknowledgement cannot change the triggering fact.
    QVERIFY(!direct.exec(QStringLiteral("DELETE FROM alerts WHERE id=%1").arg(f.lowAlertId)));

    const Alert after = *repository.alert(f.lowAlertId, &error);
    const AlertAck ackAfter = *repository.alertAck(f.lowAlertId, &error);
    QCOMPARE(after.id, before.id);
    QCOMPARE(after.sessionId, before.sessionId);
    QCOMPARE(after.resultId, before.resultId);
    QCOMPARE(after.ruleId, before.ruleId);
    QCOMPARE(after.ruleVersion, before.ruleVersion);
    QCOMPARE(after.alertKind, before.alertKind);
    QCOMPARE(after.thresholdBpm, before.thresholdBpm);
    QCOMPARE(after.measuredBpm, before.measuredBpm);
    QCOMPARE(after.qualityGrade, before.qualityGrade);
    QCOMPARE(after.triggeredAtUtcMs, before.triggeredAtUtcMs);
    QCOMPARE(ackAfter.id, ackBefore.id);
    QCOMPARE(ackAfter.acknowledgedBy, ackBefore.acknowledgedBy);
    QCOMPARE(ackAfter.acknowledgedAtUtcMs, ackBefore.acknowledgedAtUtcMs);
    QCOMPARE(ackAfter.note, ackBefore.note);
    const QVector<AlertWithAck> listed = repository.alerts({}, &error);
    QCOMPARE(listed.size(), 2);
    QVERIFY(listed.first().acknowledgement.has_value());
    QVERIFY(!listed.last().acknowledgement.has_value());
}

void StorageTest::backupRestoreRoundTripAndIsolation()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const QString sourceRoot = temp.filePath(QStringLiteral("source"));
    StorageLocations sourceLocations = StorageLocations::fromRoot(sourceRoot);
    StorageError error;
    std::unique_ptr<Database> database = Database::open(sourceLocations, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    Fixture f;
    QString why;
    {
        StorageRepository repository(*database);
        QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));
    }
    BackupService service(*database);

    // A live WAL connection must still yield one self-contained backup file.
    QVERIFY(database->beginImmediate(&error));
    QVERIFY(!service.createBackup(temp.filePath(QStringLiteral("transaction-backup")), &error));
    QCOMPARE(error.code, QStringLiteral("BACKUP_TRANSACTION_ACTIVE"));
    database->rollback();

    const std::optional<BackupInfo> info = service.createBackup(temp.filePath(QStringLiteral("backups")), &error);
    QVERIFY2(info.has_value(), qPrintable(describe(error)));
    QVERIFY(QFileInfo::exists(info->backupFile));
    QVERIFY(QFileInfo::exists(info->manifestFile));
    QCOMPARE(info->schemaVersion, 6);
    QCOMPARE(info->sha256.size(), 64);
    QVERIFY(info->fileSizeBytes > 0);
    QCOMPARE(info->tableCounts.value(QStringLiteral("subjects")), qint64(1));
    QCOMPARE(info->tableCounts.value(QStringLiteral("raw_samples")), qint64(4));
    QCOMPARE(info->tableCounts.value(QStringLiteral("processed_results")), qint64(3));
    QCOMPARE(info->tableCounts.value(QStringLiteral("alerts")), qint64(2));
    QCOMPARE(info->tableCounts.value(QStringLiteral("alert_acks")), qint64(1));
    QCOMPARE(info->tableCounts.value(QStringLiteral("calibration_records")), qint64(1));
    QVERIFY(!QFileInfo::exists(info->backupFile + QStringLiteral("-wal")));
    QFile manifestFile(info->manifestFile);
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    QJsonParseError parseError;
    const QJsonDocument manifest = QJsonDocument::fromJson(manifestFile.readAll(), &parseError);
    QVERIFY(parseError.error == QJsonParseError::NoError && manifest.isObject());
    QCOMPARE(manifest.object().value(QStringLiteral("sha256")).toString(), info->sha256);
    QCOMPARE(static_cast<qint64>(manifest.object().value(QStringLiteral("file_size_bytes")).toDouble()),
             info->fileSizeBytes);

    // Change the live database after the snapshot. Restore must not include it.
    {
        StorageRepository repository(*database);
        Subject later;
        later.alias = QStringLiteral("Added-After-Backup");
        later.createdAtUtcMs = kT0 + 20000;
        later.updatedAtUtcMs = kT0 + 20000;
        QVERIFY(repository.insertSubject(later, &error) > 0);
        QCOMPARE(repository.alerts({}, &error).size(), 2);
    }

    int version = 0;
    QString sha;
    QMap<QString, qint64> checkedCounts;
    QVERIFY2(BackupService::validateBackupFile(info->backupFile, &version, &sha, &checkedCounts, &error),
             qPrintable(describe(error)));
    QCOMPARE(version, 6);
    QCOMPARE(sha, info->sha256);
    QCOMPARE(checkedCounts, info->tableCounts);

    const QString targetRoot = temp.filePath(QStringLiteral("restored-empty-root"));
    QVERIFY(!QFileInfo::exists(targetRoot));
    const std::optional<RestoreInfo> restored = BackupService::restoreBackup(info->backupFile, targetRoot, &error);
    QVERIFY2(restored.has_value(), qPrintable(describe(error)));
    QVERIFY(QFileInfo::exists(restored->databasePath));
    QCOMPARE(restored->schemaVersion, 6);
    QCOMPARE(restored->sha256, info->sha256);
    QCOMPARE(restored->tableCounts, info->tableCounts);
    QVERIFY(!QFileInfo::exists(restored->databasePath + QStringLiteral(".restoring")));

    // Reopening the restored root exercises real application startup on it.
    const StorageLocations restoredLocations = StorageLocations::fromRoot(targetRoot);
    std::unique_ptr<Database> reopened = Database::open(restoredLocations, &error);
    QVERIFY2(reopened != nullptr, qPrintable(describe(error)));
    StorageRepository restoredRepo(*reopened);
    QCOMPARE(reopened->schemaVersion(&error), 6);
    QCOMPARE(restoredRepo.alerts({}, &error).size(), 2);
    QVERIFY(restoredRepo.alerts({}, &error).first().acknowledgement.has_value());
    QSqlQuery subjectQuery(reopened->connection());
    QVERIFY(subjectQuery.exec(QStringLiteral("SELECT COUNT(*) FROM subjects")) && subjectQuery.next());
    QCOMPARE(subjectQuery.value(0).toInt(), 1);
    subjectQuery.finish();
    QSqlQuery aliasQuery(reopened->connection());
    QVERIFY(aliasQuery.exec(QStringLiteral("SELECT alias FROM subjects")) && aliasQuery.next());
    QCOMPARE(aliasQuery.value(0).toString(), QStringLiteral("Demo-Subject-A"));
    aliasQuery.finish();
    QSqlQuery fk(reopened->connection());
    QVERIFY(fk.exec(QStringLiteral("PRAGMA foreign_key_check")));
    QVERIFY(!fk.next());
    fk.finish();
    QSqlQuery integrity(reopened->connection());
    QVERIFY(integrity.exec(QStringLiteral("PRAGMA integrity_check")) && integrity.next());
    QCOMPARE(integrity.value(0).toString(), QStringLiteral("ok"));
    integrity.finish();
    QSqlQuery countRaw(reopened->connection());
    QVERIFY(countRaw.exec(QStringLiteral("SELECT COUNT(*) FROM raw_samples")) && countRaw.next());
    QCOMPARE(countRaw.value(0).toInt(), 4);
    countRaw.finish();
    QSqlQuery countAlerts(reopened->connection());
    QVERIFY(countAlerts.exec(QStringLiteral("SELECT COUNT(*) FROM alerts")) && countAlerts.next());
    QCOMPARE(countAlerts.value(0).toInt(), 2);
    countAlerts.finish();
    QSqlQuery countAcks(reopened->connection());
    QVERIFY(countAcks.exec(QStringLiteral("SELECT COUNT(*) FROM alert_acks")) && countAcks.next());
    QCOMPARE(countAcks.value(0).toInt(), 1);
    countAcks.finish();
    const Alert restoredAlert = *restoredRepo.alert(f.lowAlertId, &error);
    QCOMPARE(restoredAlert.measuredBpm, 54.5);
    QCOMPARE(restoredRepo.alertAck(f.lowAlertId, &error)->acknowledgedBy, QStringLiteral("teacher-demo"));

    // Source stays usable after online backup, and the restored root is isolated.
    QCOMPARE(StorageRepository(*database).alerts({}, &error).size(), 2);
    QSqlQuery liveSubjects(database->connection());
    QVERIFY(liveSubjects.exec(QStringLiteral("SELECT COUNT(*) FROM subjects")) && liveSubjects.next());
    QCOMPARE(liveSubjects.value(0).toInt(), 2);

    // Reusing a non-empty destination is refused without modifying existing bytes.
    const QByteArray databaseBytesBefore = [&]() {
        QFile file(restored->databasePath);
        if (!file.open(QIODevice::ReadOnly)) {
            return QByteArray();
        }
        return file.readAll();
    }();
    reopened.reset();
    QVERIFY(!databaseBytesBefore.isEmpty());
    QVERIFY(!BackupService::restoreBackup(info->backupFile, targetRoot, &error));
    QCOMPARE(error.code, QStringLiteral("RESTORE_TARGET_NOT_EMPTY"));
    QFile databaseAfter(restored->databasePath);
    QVERIFY(databaseAfter.open(QIODevice::ReadOnly));
    QCOMPARE(databaseAfter.readAll(), databaseBytesBefore);
}

void StorageTest::backupRejectsTamperingAndUnsafeTargets()
{
    TempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = Database::open(
        StorageLocations::fromRoot(temp.filePath(QStringLiteral("source"))), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    StorageRepository repository(*database);
    Fixture f;
    QString why;
    QVERIFY2(makeFixture(*database, repository, f, &why), qPrintable(why));
    BackupService service(*database);
    const std::optional<BackupInfo> info = service.createBackup(temp.filePath(QStringLiteral("backups")), &error);
    QVERIFY2(info.has_value(), qPrintable(describe(error)));

    // A sentinel in an existing directory proves restore refuses to overwrite.
    const QString sentinelDir = temp.filePath(QStringLiteral("occupied"));
    QVERIFY(QDir().mkpath(sentinelDir));
    QFile sentinel(QDir(sentinelDir).filePath(QStringLiteral("keep.txt")));
    QVERIFY(sentinel.open(QIODevice::WriteOnly));
    QCOMPARE(sentinel.write("do not touch"), qint64(12));
    sentinel.close();
    QVERIFY(!BackupService::restoreBackup(info->backupFile, sentinelDir, &error));
    QCOMPARE(error.code, QStringLiteral("RESTORE_TARGET_NOT_EMPTY"));
    QVERIFY(sentinel.open(QIODevice::ReadOnly));
    QCOMPARE(sentinel.readAll(), QByteArray("do not touch"));
    sentinel.close();
    QVERIFY(!QFileInfo::exists(QDir(sentinelDir).filePath(QStringLiteral("db/pulselab.sqlite3"))));

    // A target path that is a regular file is refused.
    const QString fileTarget = temp.filePath(QStringLiteral("not-a-directory.txt"));
    QFile targetFile(fileTarget);
    QVERIFY(targetFile.open(QIODevice::WriteOnly));
    QCOMPARE(targetFile.write("target"), qint64(6));
    targetFile.close();
    QVERIFY(!BackupService::restoreBackup(info->backupFile, fileTarget, &error));
    QCOMPARE(error.code, QStringLiteral("RESTORE_TARGET_NOT_DIRECTORY"));

    // An exact-byte copy without a manifest is still structurally validated.
    const QString plainCopy = temp.filePath(QStringLiteral("plain-copy.sqlite3"));
    QVERIFY(QFile::copy(info->backupFile, plainCopy));
    int version = 0;
    QVERIFY2(BackupService::validateBackupFile(plainCopy, &version, nullptr, nullptr, &error),
             qPrintable(describe(error)));
    QCOMPARE(version, 6);

    // Tamper with the backed-up file while leaving the companion manifest intact.
    const QString tamperedDir = temp.filePath(QStringLiteral("tampered"));
    QVERIFY(QDir().mkpath(tamperedDir));
    const QString tamperedBackup = QDir(tamperedDir).filePath(QStringLiteral("pulselab-tampered.sqlite3"));
    QVERIFY(QFile::copy(info->backupFile, tamperedBackup));
    QVERIFY(QFile::copy(info->manifestFile,
                        QDir(tamperedDir).filePath(QStringLiteral("pulselab-tampered.json"))));
    {
        QFile file(tamperedBackup);
        QVERIFY(file.open(QIODevice::ReadWrite | QIODevice::Append));
        QCOMPARE(file.write("tampered-byte"), qint64(13));
        file.close();
    }
    QVERIFY(!BackupService::validateBackupFile(tamperedBackup, nullptr, nullptr, nullptr, &error));
    QCOMPARE(error.code, QStringLiteral("BACKUP_CHECKSUM_MISMATCH"));
    const QString emptyTarget = temp.filePath(QStringLiteral("rejected-restore"));
    QVERIFY(!BackupService::restoreBackup(tamperedBackup, emptyTarget, &error));
    QCOMPARE(error.code, QStringLiteral("BACKUP_CHECKSUM_MISMATCH"));
    QVERIFY(!QFileInfo::exists(emptyTarget));

    // Structural damage is rejected even when no sidecar manifest exists.
    const QString damaged = temp.filePath(QStringLiteral("damaged-no-manifest.sqlite3"));
    QVERIFY(QFile::copy(info->backupFile, damaged));
    {
        QFile file(damaged);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.seek(100));
        QCOMPARE(file.write(QByteArray(200, '\x7f')), qint64(200));
        file.close();
    }
    QVERIFY(!BackupService::validateBackupFile(damaged, nullptr, nullptr, nullptr, &error));
    QVERIFY(!error.code.isEmpty());
    QVERIFY(error.isError());

    // Missing input never yields a misleading success.
    QVERIFY(!BackupService::validateBackupFile(temp.filePath(QStringLiteral("missing.sqlite3")),
                                              nullptr, nullptr, nullptr, &error));
    QCOMPARE(error.code, QStringLiteral("BACKUP_FILE_MISSING"));
}

QTEST_GUILESS_MAIN(StorageTest)
