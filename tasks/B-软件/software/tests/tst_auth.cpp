#include "services/auth_service.h"
#include "services/password_hasher.h"
#include "storage/account_repository.h"
#include "storage/database.h"
#include "storage/migrations.h"
#include "storage/storage_paths.h"
#include "ui/application_controller.h"
#include "ui/account_settings_dialog.h"
#include "ui/login_window.h"
#include "ui/main_window.h"
#include "ui/theme.h"
#include "ui/widgets/sidebar.h"
#include "tst_auth.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QSqlError>
#include <QSqlQuery>
#include <QTabBar>
#include <QUuid>
#include <QVariant>
#include <QtTest>

#include <memory>

using pulselab::services::AccountRole;
using pulselab::services::AuthResult;
using pulselab::services::AuthService;
using pulselab::services::AuthStatus;
using pulselab::services::ProfileStatus;
using pulselab::storage::AccountRepository;
using pulselab::storage::Database;
using pulselab::storage::StorageError;
using pulselab::storage::StorageLocations;
using pulselab::ui::ApplicationController;
using pulselab::ui::AccountSettingsDialog;
using pulselab::ui::LoginWindow;
using pulselab::ui::MainWindow;

namespace {

QString describe(const StorageError &error)
{
    return error.code + QStringLiteral(": ") + error.message;
}

// Disposable databases live under the build tree, not the host TEMP folder,
// which may be restricted by a sandbox.
class AuthTempDir
{
public:
    AuthTempDir()
    {
        static const QString base = [] {
            const QString path = QDir(QCoreApplication::applicationDirPath())
                                     .absoluteFilePath(QStringLiteral("../../auth-test-work"));
            QDir().mkpath(path);
            return path;
        }();
        for (int attempt = 0; attempt < 8 && m_path.isEmpty(); ++attempt) {
            const QString candidate = QDir(base).filePath(
                QStringLiteral("auth-test-%1").arg(
                    QUuid::createUuid().toString(QUuid::Id128).left(12)));
            if (QDir().mkpath(candidate)) {
                m_path = candidate;
            }
        }
    }
    ~AuthTempDir()
    {
        if (!m_path.isEmpty()) {
            QDir(m_path).removeRecursively();
        }
    }
    bool isValid() const { return !m_path.isEmpty(); }
    QString errorString() const
    {
        return isValid() ? QString() : QStringLiteral("Cannot create test directory under build tree.");
    }
    QString filePath(const QString &relative) const { return QDir(m_path).filePath(relative); }

private:
    QString m_path;
};

std::unique_ptr<Database> openDatabase(AuthTempDir &temp, StorageError *error = nullptr)
{
    StorageError localError;
    std::unique_ptr<Database> database =
        Database::open(StorageLocations::fromRoot(temp.filePath(QStringLiteral("root"))),
                       error ? error : &localError);
    return database;
}

} // namespace

void AuthTest::initTestCase()
{
    qRegisterMetaType<pulselab::services::AccountRole>("pulselab::services::AccountRole");
    pulselab::ui::theme::apply(*qApp);
    QVERIFY(QFile::exists(QStringLiteral(":/theme/theme.qss")));
}

void AuthTest::passwordHasherMatchesReferenceVectors()
{
    const QByteArray password("password");
    const QByteArray salt("salt");

    QCOMPARE(pulselab::services::password::pbkdf2HmacSha256(password, salt, 1).toHex(),
             QByteArray("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"));
    QCOMPARE(pulselab::services::password::pbkdf2HmacSha256(password, salt, 2).toHex(),
             QByteArray("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43"));
    QCOMPARE(pulselab::services::password::pbkdf2HmacSha256(password, salt, 4096).toHex(),
             QByteArray("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"));
    QCOMPARE(pulselab::services::password::pbkdf2HmacSha256(password, salt, 2, 40).toHex(),
             QByteArray("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43830651afcb5c862f"));

    QByteArray salt16(16, '\0');
    for (int i = 0; i < salt16.size(); ++i) {
        salt16[i] = static_cast<char>(i);
    }
    QCOMPARE(pulselab::services::password::pbkdf2HmacSha256(QStringLiteral("密码1234").toUtf8(),
                                                            salt16, 1000).toHex(),
             QByteArray("c7a3eb1ded6ad01db4f3d72d38b8968d22d62750342c21194b72bd7946055c35"));
}

void AuthTest::migrationAddsLocalAccountsTable()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const std::unique_ptr<Database> database = openDatabase(temp, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    QCOMPARE(database->schemaVersion(&error), 5);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));

    QSqlQuery columns(database->connection());
    QVERIFY2(columns.exec(QStringLiteral("PRAGMA table_info(app_users)")),
             qPrintable(columns.lastError().text()));
    QStringList names;
    while (columns.next()) {
        names.append(columns.value(1).toString());
    }
    QCOMPARE(names, QStringList({
        QStringLiteral("id"), QStringLiteral("login_id"), QStringLiteral("role"),
        QStringLiteral("password_salt"), QStringLiteral("password_hash"),
        QStringLiteral("kdf_algorithm"), QStringLiteral("kdf_iterations"),
        QStringLiteral("is_active"), QStringLiteral("created_at_utc_ms"),
        QStringLiteral("updated_at_utc_ms"), QStringLiteral("last_login_at_utc_ms"),
        QStringLiteral("nickname"), QStringLiteral("phone_number")
    }));

    // Plaintext-like BLOB payloads and arbitrary roles are rejected by SQLite.
    QSqlQuery bad(database->connection());
    QVERIFY(bad.prepare(QStringLiteral(
        "INSERT INTO app_users (login_id, role, password_salt, password_hash, "
        "kdf_algorithm, kdf_iterations, is_active, created_at_utc_ms, updated_at_utc_ms) "
        "VALUES (?, ?, ?, ?, ?, ?, 1, 1, 1)")));
    bad.addBindValue(QStringLiteral("not_valid"));
    bad.addBindValue(QStringLiteral("ADMIN"));
    bad.addBindValue(QByteArray("plaintext-password"));
    bad.addBindValue(QByteArray("plaintext-password"));
    bad.addBindValue(QStringLiteral("PBKDF2-HMAC-SHA256"));
    bad.addBindValue(210000);
    QVERIFY(!bad.exec());

    // Upgrade path: build a real v1 file with the delivered initial migration,
    // place a teaching record in it, then reopen through the current app. Only
    // v2–v4 may be appended; the existing v1 row and migration history stay intact.
    AuthTempDir legacyTemp;
    QVERIFY2(legacyTemp.isValid(), qPrintable(legacyTemp.errorString()));
    StorageError legacyError;
    const StorageLocations legacyLocations =
        StorageLocations::fromRoot(legacyTemp.filePath(QStringLiteral("legacy-root")));
    QVERIFY2(legacyLocations.prepare(&legacyError), qPrintable(describe(legacyError)));
    const QList<pulselab::storage::MigrationInfo> catalog = pulselab::storage::migrationCatalog(&legacyError);
    QVERIFY2(!legacyError.isError(), qPrintable(describe(legacyError)));
    QCOMPARE(catalog.size(), 5);
    QCOMPARE(catalog.at(0).version, 1);
    const QString legacyConnection =
        QStringLiteral("auth-v1-upgrade-%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
    {
        QSqlDatabase legacyDatabase = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), legacyConnection);
        legacyDatabase.setDatabaseName(legacyLocations.databasePath);
        QVERIFY2(legacyDatabase.open(), qPrintable(legacyDatabase.lastError().text()));
        QSqlQuery setup(legacyDatabase);
        QVERIFY2(setup.exec(QStringLiteral("PRAGMA foreign_keys = ON")), qPrintable(setup.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral("BEGIN IMMEDIATE")), qPrintable(setup.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral(
                     "CREATE TABLE schema_migrations ("
                     "version INTEGER PRIMARY KEY CHECK(version >= 1), "
                     "name TEXT NOT NULL UNIQUE, checksum TEXT NOT NULL, "
                     "applied_at_utc_ms INTEGER NOT NULL CHECK(applied_at_utc_ms >= 0)"
                     ") STRICT")),
                 qPrintable(setup.lastError().text()));
        for (const QString &statement : catalog.at(0).statements) {
            QVERIFY2(setup.exec(statement), qPrintable(setup.lastError().text()));
        }
        QSqlQuery record(legacyDatabase);
        QVERIFY(record.prepare(QStringLiteral(
            "INSERT INTO schema_migrations(version, name, checksum, applied_at_utc_ms) VALUES(?, ?, ?, ?)")));
        record.addBindValue(1);
        record.addBindValue(catalog.at(0).name);
        record.addBindValue(catalog.at(0).checksum);
        record.addBindValue(1000);
        QVERIFY2(record.exec(), qPrintable(record.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral(
                     "INSERT INTO subjects(alias, is_active, created_at_utc_ms, updated_at_utc_ms) "
                     "VALUES('教学甲-旧版', 1, 1000, 1000)")),
                 qPrintable(setup.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral("COMMIT")), qPrintable(setup.lastError().text()));
        legacyDatabase.close();
    }
    QSqlDatabase::removeDatabase(legacyConnection);

    const std::unique_ptr<Database> upgraded = Database::open(legacyLocations, &legacyError);
    QVERIFY2(upgraded != nullptr, qPrintable(describe(legacyError)));
    QCOMPARE(upgraded->schemaVersion(&legacyError), 5);
    QVERIFY2(!legacyError.isError(), qPrintable(describe(legacyError)));
    QSqlQuery afterUpgrade(upgraded->connection());
    QVERIFY(afterUpgrade.exec(QStringLiteral("SELECT alias FROM subjects")));
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toString(), QStringLiteral("教学甲-旧版"));
    QVERIFY(!afterUpgrade.next());
    QVERIFY(afterUpgrade.exec(QStringLiteral(
        "SELECT version, name, checksum FROM schema_migrations ORDER BY version")));
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(), 1);
    QCOMPARE(afterUpgrade.value(1).toString(), catalog.at(0).name);
    QCOMPARE(afterUpgrade.value(2).toString(), catalog.at(0).checksum);
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(), 2);
    QCOMPARE(afterUpgrade.value(1).toString(), catalog.at(1).name);
    QCOMPARE(afterUpgrade.value(2).toString(), catalog.at(1).checksum);
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(), 3);
    QCOMPARE(afterUpgrade.value(1).toString(), catalog.at(2).name);
    QCOMPARE(afterUpgrade.value(2).toString(), catalog.at(2).checksum);
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(), 4);
    QCOMPARE(afterUpgrade.value(1).toString(), catalog.at(3).name);
    QCOMPARE(afterUpgrade.value(2).toString(), catalog.at(3).checksum);
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(),5);
    QCOMPARE(afterUpgrade.value(2).toString(),catalog.at(4).checksum);
    QVERIFY(!afterUpgrade.next());
    QVERIFY(afterUpgrade.exec(QStringLiteral("SELECT COUNT(*) FROM app_users")));
    QVERIFY(afterUpgrade.next());
    QCOMPARE(afterUpgrade.value(0).toInt(), 0);
}

void AuthTest::registrationIsFirstRunAndRoleSafe()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);

    QVERIFY(!auth.hasAdministrator());
    QCOMPARE(auth.accountCount(), qint64(0));
    QCOMPARE(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                               QStringLiteral("AlicePass#2026")).status,
             AuthStatus::SetupRequired);
    QCOMPARE(auth.accountCount(), qint64(0));

    QCOMPARE(auth.bootstrapAdministrator(QStringLiteral("ab"), QStringLiteral("AdminPass#2026"),
                                         QStringLiteral("AdminPass#2026")).status,
             AuthStatus::InvalidId);
    QCOMPARE(auth.bootstrapAdministrator(QStringLiteral("admin_root"), QStringLiteral("short"),
                                         QStringLiteral("short")).status,
             AuthStatus::InvalidPassword);
    QCOMPARE(auth.bootstrapAdministrator(QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"),
                                         QStringLiteral("AdminPass#2027")).status,
             AuthStatus::PasswordMismatch);
    QCOMPARE(auth.accountCount(), qint64(0));

    const AuthResult admin = auth.bootstrapAdministrator(
        QStringLiteral("  admin_root  "), QStringLiteral("AdminPass#2026"),
        QStringLiteral("AdminPass#2026"));
    QCOMPARE(admin.status, AuthStatus::Ok);
    QVERIFY(admin.accountId > 0);
    QCOMPARE(admin.loginId, QStringLiteral("admin_root"));
    QCOMPARE(admin.role, AccountRole::Admin);
    QVERIFY(auth.hasAdministrator());
    QCOMPARE(auth.accountCount(), qint64(1));

    QCOMPARE(auth.bootstrapAdministrator(QStringLiteral("root_two"), QStringLiteral("RootPass#2026"),
                                         QStringLiteral("RootPass#2026")).status,
             AuthStatus::AdministratorExists);
    QCOMPARE(auth.accountCount(), qint64(1));

    const QStringList invalidIds = {
        QStringLiteral("ab"), QStringLiteral("has space"), QStringLiteral("中文账号"),
        QStringLiteral("slash/id"), QString(33, QLatin1Char('a'))
    };
    for (const QString &id : invalidIds) {
        QCOMPARE(auth.registerUser(id, QStringLiteral("UserPass#2026"),
                                   QStringLiteral("UserPass#2026")).status,
                 AuthStatus::InvalidId);
    }
    QCOMPARE(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("short"),
                               QStringLiteral("short")).status,
             AuthStatus::InvalidPassword);
    QCOMPARE(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                               QStringLiteral("AlicePass#2027")).status,
             AuthStatus::PasswordMismatch);

    const AuthResult alice = auth.registerUser(QStringLiteral("alice_01"),
                                                QStringLiteral("AlicePass#2026"),
                                                QStringLiteral("AlicePass#2026"));
    QCOMPARE(alice.status, AuthStatus::Ok);
    QVERIFY(alice.accountId > admin.accountId);
    QCOMPARE(alice.role, AccountRole::User);
    QCOMPARE(auth.accountCount(), qint64(2));
    QCOMPARE(auth.registerUser(QStringLiteral("ALICE_01"), QStringLiteral("OtherPass#2026"),
                               QStringLiteral("OtherPass#2026")).status,
             AuthStatus::DuplicateId);
    QCOMPARE(auth.bootstrapAdministrator(QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"),
                                         QStringLiteral("AdminPass#2026")).status,
             AuthStatus::AdministratorExists);
    QCOMPARE(auth.accountCount(), qint64(2));

    // Punctuation in the documented ID alphabet is allowed.
    QCOMPARE(auth.registerUser(QStringLiteral("a.b-c_1"), QStringLiteral("12345678"),
                               QStringLiteral("12345678")).status,
             AuthStatus::Ok);
    QCOMPARE(auth.accountCount(), qint64(3));
}

void AuthTest::credentialsAreSaltedAndNotStoredInPlaintext()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);
    const QByteArray sharedPassword("SamePassword#2026");
    QVERIFY(auth.bootstrapAdministrator(QStringLiteral("admin_root"), sharedPassword,
                                        sharedPassword).succeeded());
    QVERIFY(auth.registerUser(QStringLiteral("alice_01"), sharedPassword, sharedPassword).succeeded());
    QVERIFY(auth.registerUser(QStringLiteral("bob_02"), sharedPassword, sharedPassword).succeeded());

    AccountRepository accounts(*database);
    const auto admin = accounts.accountByLoginId(QStringLiteral("ADMIN_ROOT"));
    const auto alice = accounts.accountByLoginId(QStringLiteral("alice_01"));
    QVERIFY(admin.has_value() && alice.has_value());
    QCOMPARE(admin->role, QStringLiteral("ADMIN"));
    QCOMPARE(alice->role, QStringLiteral("USER"));
    QCOMPARE(admin->kdfAlgorithm, QStringLiteral("PBKDF2-HMAC-SHA256"));
    QCOMPARE(admin->kdfIterations, pulselab::services::password::kDefaultIterations);
    QCOMPARE(admin->passwordSalt.size(), 16);
    QCOMPARE(admin->passwordHash.size(), 32);
    QVERIFY(!admin->lastLoginAtUtcMs.has_value());
    QVERIFY(admin->passwordSalt != alice->passwordSalt);
    QVERIFY(admin->passwordHash != alice->passwordHash);
    QVERIFY(!admin->passwordHash.contains(sharedPassword));
    QVERIFY(!alice->passwordHash.contains(sharedPassword));

    QSqlQuery raw(database->connection());
    QVERIFY(raw.exec(QStringLiteral("SELECT password_hash, password_salt FROM app_users")));
    int rows = 0;
    while (raw.next()) {
        ++rows;
        QCOMPARE(raw.value(0).typeId(), QMetaType::QByteArray);
        QVERIFY(raw.value(0).toByteArray() != sharedPassword);
        QVERIFY(raw.value(1).toByteArray() != sharedPassword);
    }
    QCOMPARE(rows, 3);
}

void AuthTest::loginRequiresCorrectPasswordRoleAndActiveAccount()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);
    const AuthResult admin = auth.bootstrapAdministrator(
        QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"), QStringLiteral("AdminPass#2026"));
    const AuthResult alice = auth.registerUser(
        QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"), QStringLiteral("AlicePass#2026"));
    const AuthResult bob = auth.registerUser(
        QStringLiteral("bob_02"), QStringLiteral("BobPass#2026"), QStringLiteral("BobPass#2026"));
    const AuthResult sleepy = auth.registerUser(
        QStringLiteral("sleepy_03"), QStringLiteral("SleepyPass#2026"), QStringLiteral("SleepyPass#2026"));
    QVERIFY(admin.succeeded() && alice.succeeded() && bob.succeeded() && sleepy.succeeded());
    QSqlQuery disable(database->connection());
    QVERIFY(disable.exec(QStringLiteral(
        "UPDATE app_users SET is_active = 0 WHERE login_id = 'sleepy_03'")));

    const auto invalid = [&](const QString &id, const QString &password, AccountRole role) {
        return auth.authenticate(id, password, role).status == AuthStatus::InvalidCredentials;
    };
    QVERIFY(invalid(QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"), AccountRole::User));
    QVERIFY(invalid(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"), AccountRole::Admin));
    QVERIFY(invalid(QStringLiteral("admin_root"), QStringLiteral("WrongPass#2026"), AccountRole::Admin));
    QVERIFY(invalid(QStringLiteral("no_such_id"), QStringLiteral("Whatever#2026"), AccountRole::User));
    QVERIFY(invalid(QStringLiteral("alice_01"), QString(), AccountRole::User));
    QVERIFY(invalid(QString(), QStringLiteral("AlicePass#2026"), AccountRole::User));
    QVERIFY(invalid(QStringLiteral("sleepy_03"), QStringLiteral("SleepyPass#2026"), AccountRole::User));

    AccountRepository accounts(*database);
    QVERIFY(!accounts.accountByLoginId(QStringLiteral("bob_02"))->lastLoginAtUtcMs.has_value());
    QVERIFY(!accounts.accountByLoginId(QStringLiteral("alice_01"))->lastLoginAtUtcMs.has_value());

    const AuthResult aliceLogin = auth.authenticate(
        QStringLiteral("  ALICE_01  "), QStringLiteral("AlicePass#2026"), AccountRole::User);
    QCOMPARE(aliceLogin.status, AuthStatus::Ok);
    QCOMPARE(aliceLogin.accountId, alice.accountId);
    QCOMPARE(aliceLogin.loginId, QStringLiteral("alice_01"));
    QCOMPARE(aliceLogin.role, AccountRole::User);
    const auto aliceAfter = accounts.accountByLoginId(QStringLiteral("alice_01"));
    QVERIFY(aliceAfter->lastLoginAtUtcMs.has_value());
    QVERIFY(*aliceAfter->lastLoginAtUtcMs >= aliceAfter->createdAtUtcMs);

    const AuthResult adminLogin = auth.authenticate(
        QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"), AccountRole::Admin);
    QCOMPARE(adminLogin.status, AuthStatus::Ok);
    QCOMPARE(adminLogin.accountId, admin.accountId);
    QCOMPARE(adminLogin.loginId, QStringLiteral("admin_root"));
    QCOMPARE(adminLogin.role, AccountRole::Admin);
    QVERIFY(accounts.accountByLoginId(QStringLiteral("admin_root"))->lastLoginAtUtcMs.has_value());

    // A failed login never updates the timestamp of an otherwise valid user.
    QVERIFY(invalid(QStringLiteral("bob_02"), QStringLiteral("Nope#2026"), AccountRole::User));
    QVERIFY(!accounts.accountByLoginId(QStringLiteral("bob_02"))->lastLoginAtUtcMs.has_value());
    QVERIFY(!accounts.accountByLoginId(QStringLiteral("sleepy_03"))->lastLoginAtUtcMs.has_value());
}

void AuthTest::loginUiShowsRequiredFieldsButtonsAndFailureText()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);
    QVERIFY(auth.bootstrapAdministrator(QStringLiteral("admin_root"),
                                        QStringLiteral("AdminPass#2026"),
                                        QStringLiteral("AdminPass#2026")).succeeded());
    QVERIFY(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                              QStringLiteral("AlicePass#2026")).succeeded());

    LoginWindow window(auth);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(80);
    QCOMPARE(window.windowTitle(), QStringLiteral("脉迹 PulseLab · 登录"));
    QCOMPARE(window.loginIdEdit()->objectName(), QStringLiteral("loginIdEdit"));
    QCOMPARE(window.passwordEdit()->objectName(), QStringLiteral("passwordEdit"));
    QCOMPARE(window.passwordEdit()->echoMode(), QLineEdit::Password);
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("loginIdEditLabel"))->text(), QStringLiteral("ID"));
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("passwordEditLabel"))->text(), QStringLiteral("密码"));
    QCOMPARE(window.adminLoginButton()->text(), QStringLiteral("管理员登录"));
    QCOMPARE(window.userLoginButton()->text(), QStringLiteral("用户登录"));
    QVERIFY(window.adminLoginButton()->isVisible());
    QVERIFY(window.userLoginButton()->isVisible());
    QVERIFY(window.loginIdEdit()->isVisible());
    QVERIFY(window.passwordEdit()->isVisible());
    QCOMPARE(window.registrationButton()->text(), QStringLiteral("注册用户账号"));

    // The two primary actions share one row: administrator on the left, user on the right.
    const QPoint adminPos = window.adminLoginButton()->mapTo(&window, QPoint(0, 0));
    const QPoint userPos = window.userLoginButton()->mapTo(&window, QPoint(0, 0));
    QCOMPARE(adminPos.y(), userPos.y());
    QVERIFY(adminPos.x() < userPos.x());
    QVERIFY(window.adminLoginButton()->width() == window.userLoginButton()->width());

    QSignalSpy authenticatedSpy(&window, &LoginWindow::authenticated);
    window.loginIdEdit()->setText(QStringLiteral("alice_01"));
    window.passwordEdit()->setText(QStringLiteral("WrongPass#2026"));
    QTest::mouseClick(window.userLoginButton(), Qt::LeftButton);
    QCOMPARE(window.messageLabel()->text(), QStringLiteral("ID或密码错误"));
    QCOMPARE(window.passwordEdit()->text(), QString());
    QCOMPARE(authenticatedSpy.count(), 0);
    QVERIFY(window.isVisible());

    window.loginIdEdit()->setText(QStringLiteral("no_such_id"));
    window.passwordEdit()->setText(QStringLiteral("AlicePass#2026"));
    QTest::mouseClick(window.adminLoginButton(), Qt::LeftButton);
    QCOMPARE(window.messageLabel()->text(), QStringLiteral("ID或密码错误"));
    QCOMPARE(authenticatedSpy.count(), 0);

    window.loginIdEdit()->setText(QStringLiteral("alice_01"));
    window.passwordEdit()->setText(QStringLiteral("AlicePass#2026"));
    QTest::mouseClick(window.adminLoginButton(), Qt::LeftButton);
    QCOMPARE(window.messageLabel()->text(), QStringLiteral("ID或密码错误"));
    QCOMPARE(authenticatedSpy.count(), 0);

    window.close();
    QTest::qWait(20);
}

void AuthTest::loginUiEntersExistingProgramForBothRoles()
{
    struct Case {
        AccountRole role;
        QString id;
        QString password;
        QString expectedText;
    };
    const QList<Case> cases = {
        {AccountRole::Admin, QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"),
         QStringLiteral("管理员登录")},
        {AccountRole::User, QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
         QStringLiteral("用户登录")}
    };

    for (const Case &testCase : cases) {
        AuthTempDir temp;
        QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
        const std::unique_ptr<Database> database = openDatabase(temp);
        QVERIFY(database != nullptr);
        AuthService auth(*database);
        QVERIFY(auth.bootstrapAdministrator(QStringLiteral("admin_root"),
                                            QStringLiteral("AdminPass#2026"),
                                            QStringLiteral("AdminPass#2026")).succeeded());
        QVERIFY(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                                  QStringLiteral("AlicePass#2026")).succeeded());

        ApplicationController controller(auth);
        controller.start();
        LoginWindow *login = controller.loginWindow();
        QVERIFY(login != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(login));
        QTest::qWait(60);
        QCOMPARE(login->windowTitle(), QStringLiteral("脉迹 PulseLab · 登录"));
        QVERIFY(controller.mainWindow() == nullptr);
        QVERIFY(login->isVisible());

        QSignalSpy signedInSpy(&controller, &ApplicationController::signedIn);
        login->loginIdEdit()->setText(testCase.id);
        login->passwordEdit()->setText(testCase.password);
        QPushButton *button = testCase.role == AccountRole::Admin
                                  ? login->adminLoginButton()
                                  : login->userLoginButton();
        QCOMPARE(button->text(), testCase.expectedText);
        QTest::mouseClick(button, Qt::LeftButton);

        QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() != nullptr, 5000);
        MainWindow *main = controller.mainWindow();
        QVERIFY(QTest::qWaitForWindowExposed(main));
        QTest::qWait(80);
        QVERIFY(main->isVisible());
        QVERIFY(!login->isVisible());
        QCOMPARE(main->pageCount(), 6);
        QCOMPARE(main->currentPageIndex(), 0);
        QCOMPARE(main->windowTitle(), QStringLiteral("脉迹 PulseLab · 教学脉搏监测"));
        QCOMPARE(main->pageTitles(), pulselab::ui::Sidebar::pageNames());
        QCOMPARE(controller.activeRole(), testCase.role);
        QCOMPARE(controller.activeLoginId(), testCase.id);
        QCOMPARE(controller.activeNickname(), testCase.id);
        QCOMPARE(login->passwordEdit()->text(), QString());
        QCOMPARE(signedInSpy.count(), 1);
        auto *badge = main->findChild<QPushButton *>(QStringLiteral("userMenuButton"));
        QVERIFY(badge != nullptr);
        QVERIFY(badge->isVisible());
        auto *badgeNickname = badge->findChild<QLabel *>(QStringLiteral("userNicknameLabel"));
        auto *badgeRole = badge->findChild<QLabel *>(QStringLiteral("userRoleLabel"));
        QVERIFY(badgeNickname != nullptr && badgeRole != nullptr);
        QCOMPARE(badgeNickname->text(), testCase.id);
        QCOMPARE(badgeRole->text(), testCase.role == AccountRole::Admin
                                      ? QStringLiteral("管理员") : QStringLiteral("普通用户"));
        const QPoint badgePosition = badge->mapTo(main, QPoint(0, 0));
        QVERIFY(badgePosition.x() < main->width() / 4);
        QVERIFY(badgePosition.y() > main->height() / 2);

        main->close();
        QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() == nullptr, 5000);
        QVERIFY(!login->isVisible());
        login->close();
        QTest::qWait(20);
    }
}

void AuthTest::profileMigrationBackfillsNicknameFromLoginId()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    StorageError error;
    const StorageLocations locations =
        StorageLocations::fromRoot(temp.filePath(QStringLiteral("legacy-v2-root")));
    QVERIFY2(locations.prepare(&error), qPrintable(describe(error)));
    const QList<pulselab::storage::MigrationInfo> catalog =
        pulselab::storage::migrationCatalog(&error);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    QCOMPARE(catalog.size(), 5);
    const QString legacyId = QStringLiteral("legacy_") + QString(25, QLatin1Char('a'));
    QCOMPARE(legacyId.size(), 32);
    const QByteArray oldSalt(16, '\x11');
    const QByteArray oldHash(32, '\x22');

    // Build a genuine v2 account database, then reopen it with v3 available.
    const QString connectionName =
        QStringLiteral("auth-v2-profile-migration-%1")
            .arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
    {
        QSqlDatabase legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        legacy.setDatabaseName(locations.databasePath);
        QVERIFY2(legacy.open(), qPrintable(legacy.lastError().text()));
        QSqlQuery setup(legacy);
        QVERIFY2(setup.exec(QStringLiteral("PRAGMA foreign_keys = ON")),
                 qPrintable(setup.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral("BEGIN IMMEDIATE")),
                 qPrintable(setup.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral(
                     "CREATE TABLE schema_migrations ("
                     "version INTEGER PRIMARY KEY CHECK(version >= 1), "
                     "name TEXT NOT NULL UNIQUE, checksum TEXT NOT NULL, "
                     "applied_at_utc_ms INTEGER NOT NULL CHECK(applied_at_utc_ms >= 0)"
                     ") STRICT")), qPrintable(setup.lastError().text()));
        for (int i = 0; i < 2; ++i) {
            for (const QString &statement : catalog.at(i).statements) {
                QVERIFY2(setup.exec(statement), qPrintable(setup.lastError().text()));
            }
            QSqlQuery record(legacy);
            QVERIFY(record.prepare(QStringLiteral(
                "INSERT INTO schema_migrations(version, name, checksum, applied_at_utc_ms) "
                "VALUES(?, ?, ?, ?)")));
            record.addBindValue(catalog.at(i).version);
            record.addBindValue(catalog.at(i).name);
            record.addBindValue(catalog.at(i).checksum);
            record.addBindValue(1000 + i);
            QVERIFY2(record.exec(), qPrintable(record.lastError().text()));
        }
        QSqlQuery account(legacy);
        QVERIFY(account.prepare(QStringLiteral(
            "INSERT INTO app_users(login_id, role, password_salt, password_hash, "
            "kdf_algorithm, kdf_iterations, is_active, created_at_utc_ms, updated_at_utc_ms) "
            "VALUES(?, 'ADMIN', ?, ?, 'PBKDF2-HMAC-SHA256', 210000, 1, 1500, 1500)")));
        account.addBindValue(legacyId);
        account.addBindValue(oldSalt);
        account.addBindValue(oldHash);
        QVERIFY2(account.exec(), qPrintable(account.lastError().text()));
        QVERIFY2(setup.exec(QStringLiteral("COMMIT")), qPrintable(setup.lastError().text()));
        legacy.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    const std::unique_ptr<Database> upgraded = Database::open(locations, &error);
    QVERIFY2(upgraded != nullptr, qPrintable(describe(error)));
    QCOMPARE(upgraded->schemaVersion(&error), 5);
    QVERIFY2(!error.isError(), qPrintable(describe(error)));
    AccountRepository accounts(*upgraded);
    const auto account = accounts.accountByLoginId(legacyId);
    QVERIFY(account.has_value());
    QCOMPARE(account->nickname, legacyId.left(24));
    QCOMPARE(account->phoneNumber, QString());
    QCOMPARE(account->passwordSalt, oldSalt);
    QCOMPARE(account->passwordHash, oldHash);
    QCOMPARE(account->role, QStringLiteral("ADMIN"));
    QCOMPARE(account->kdfIterations, 210000);
}

void AuthTest::profileSettingsValidateAndPersistSecurely()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);
    const AuthResult admin = auth.bootstrapAdministrator(
        QStringLiteral("admin_root"), QStringLiteral("AdminPass#2026"),
        QStringLiteral("AdminPass#2026"));
    const AuthResult alice = auth.registerUser(
        QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
        QStringLiteral("AlicePass#2026"));
    const AuthResult bob = auth.registerUser(
        QStringLiteral("bob_02"), QStringLiteral("BobPass#2026"),
        QStringLiteral("BobPass#2026"));
    QVERIFY(admin.succeeded() && alice.succeeded() && bob.succeeded());

    const auto initial = auth.accountProfile(alice.accountId);
    QVERIFY(initial.has_value());
    QCOMPARE(initial->accountId, alice.accountId);
    QCOMPARE(initial->loginId, QStringLiteral("alice_01"));
    QCOMPARE(initial->nickname, QStringLiteral("alice_01"));
    QCOMPARE(initial->phoneNumber, QString());
    QCOMPARE(initial->role, AccountRole::User);
    QVERIFY(!auth.accountProfile(999999).has_value());

    AccountRepository accounts(*database);
    const auto renamed = auth.changeNickname(
        alice.accountId, QStringLiteral("  小艾同学🌿  "));
    QCOMPARE(renamed.status, ProfileStatus::Ok);
    QCOMPARE(renamed.profile.nickname, QStringLiteral("小艾同学🌿"));
    QCOMPARE(renamed.profile.loginId, QStringLiteral("alice_01"));
    QCOMPARE(renamed.profile.role, AccountRole::User);
    QCOMPARE(accounts.accountById(alice.accountId)->nickname, QStringLiteral("小艾同学🌿"));
    QCOMPARE(accounts.accountById(admin.accountId)->nickname, QStringLiteral("admin_root"));
    QCOMPARE(accounts.accountById(bob.accountId)->nickname, QStringLiteral("bob_02"));

    const QStringList badNicknames = {
        QString(), QStringLiteral("   "), QString(25, QChar(0x4E2D)),
        QStringLiteral("小\n艾"), QStringLiteral("小\t艾"), QStringLiteral("小\u200B艾")
    };
    for (const QString &nickname : badNicknames) {
        QCOMPARE(auth.changeNickname(alice.accountId, nickname).status,
                 ProfileStatus::InvalidNickname);
    }
    QCOMPARE(accounts.accountById(alice.accountId)->nickname, QStringLiteral("小艾同学🌿"));
    QCOMPARE(auth.changeNickname(admin.accountId, QStringLiteral("系统管理员")).status,
             ProfileStatus::Ok);
    QCOMPARE(auth.accountProfile(admin.accountId)->role, AccountRole::Admin);
    QCOMPARE(auth.accountProfile(admin.accountId)->loginId, QStringLiteral("admin_root"));

    const auto beforePassword = *accounts.accountById(alice.accountId);
    QCOMPARE(auth.changePassword(alice.accountId, QStringLiteral("WrongPass#2026"),
                                 QStringLiteral("NewAlicePass#2026"),
                                 QStringLiteral("NewAlicePass#2026")).status,
             ProfileStatus::CurrentPasswordIncorrect);
    QCOMPARE(auth.changePassword(alice.accountId, QStringLiteral("AlicePass#2026"),
                                 QStringLiteral("short"), QStringLiteral("short")).status,
             ProfileStatus::InvalidNewPassword);
    QCOMPARE(auth.changePassword(alice.accountId, QStringLiteral("AlicePass#2026"),
                                 QStringLiteral("NewAlicePass#2026"),
                                 QStringLiteral("NewAlicePass#2027")).status,
             ProfileStatus::PasswordMismatch);
    QCOMPARE(auth.changePassword(alice.accountId, QStringLiteral("AlicePass#2026"),
                                 QStringLiteral("AlicePass#2026"),
                                 QStringLiteral("AlicePass#2026")).status,
             ProfileStatus::PasswordUnchanged);
    QCOMPARE(accounts.accountById(alice.accountId)->passwordHash, beforePassword.passwordHash);
    const auto changedPassword = auth.changePassword(
        alice.accountId, QStringLiteral("AlicePass#2026"),
        QStringLiteral("NewAlicePass#2026"), QStringLiteral("NewAlicePass#2026"));
    QCOMPARE(changedPassword.status, ProfileStatus::Ok);
    QCOMPARE(changedPassword.profile.nickname, QStringLiteral("小艾同学🌿"));
    const auto afterPassword = *accounts.accountById(alice.accountId);
    QVERIFY(afterPassword.passwordSalt != beforePassword.passwordSalt);
    QVERIFY(afterPassword.passwordHash != beforePassword.passwordHash);
    QCOMPARE(afterPassword.passwordSalt.size(), 16);
    QCOMPARE(afterPassword.passwordHash.size(), 32);
    QCOMPARE(afterPassword.kdfIterations, pulselab::services::password::kDefaultIterations);
    QVERIFY(afterPassword.updatedAtUtcMs >= beforePassword.updatedAtUtcMs);
    QCOMPARE(auth.authenticate(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                               AccountRole::User).status, AuthStatus::InvalidCredentials);
    QCOMPARE(auth.authenticate(QStringLiteral("alice_01"), QStringLiteral("NewAlicePass#2026"),
                               AccountRole::User).status, AuthStatus::Ok);

    const QStringList badPhones = {
        QString(), QStringLiteral("12800138000"), QStringLiteral("1380013800"),
        QStringLiteral("138001380001"), QStringLiteral("1380013800x"), QStringLiteral("138 0013 8000")
    };
    for (const QString &phone : badPhones) {
        QCOMPARE(auth.bindPhoneNumber(alice.accountId, phone).status,
                 ProfileStatus::InvalidPhoneNumber);
    }
    const auto phone = auth.bindPhoneNumber(alice.accountId, QStringLiteral(" 13800138000 "));
    QCOMPARE(phone.status, ProfileStatus::Ok);
    QCOMPARE(phone.profile.phoneNumber, QStringLiteral("13800138000"));
    QCOMPARE(phone.profile.nickname, QStringLiteral("小艾同学🌿"));
    QCOMPARE(auth.bindPhoneNumber(alice.accountId, QStringLiteral("13800138000")).status,
             ProfileStatus::Ok);
    QCOMPARE(auth.bindPhoneNumber(bob.accountId, QStringLiteral("13800138000")).status,
             ProfileStatus::PhoneAlreadyBound);
    QVERIFY(auth.accountProfile(bob.accountId)->phoneNumber.isEmpty());
    QCOMPARE(auth.bindPhoneNumber(bob.accountId, QStringLiteral("13912345678")).status,
             ProfileStatus::Ok);
    QCOMPARE(auth.bindPhoneNumber(alice.accountId, QStringLiteral("15012345678")).status,
             ProfileStatus::Ok);
    QCOMPARE(auth.bindPhoneNumber(bob.accountId, QStringLiteral("13800138000")).status,
             ProfileStatus::Ok);
    QCOMPARE(accounts.accountById(alice.accountId)->phoneNumber, QStringLiteral("15012345678"));
    QCOMPARE(accounts.accountById(bob.accountId)->phoneNumber, QStringLiteral("13800138000"));
    QCOMPARE(auth.accountProfile(alice.accountId)->role, AccountRole::User);
    QCOMPARE(auth.accountProfile(alice.accountId)->loginId, QStringLiteral("alice_01"));

    QSqlQuery disable(database->connection());
    QVERIFY(disable.prepare(QStringLiteral("UPDATE app_users SET is_active = 0 WHERE id = ?")));
    disable.addBindValue(bob.accountId);
    QVERIFY(disable.exec());
    QCOMPARE(auth.changeNickname(bob.accountId, QStringLiteral("停用账号")).status,
             ProfileStatus::AccountUnavailable);
    QCOMPARE(auth.bindPhoneNumber(bob.accountId, QStringLiteral("13712345678")).status,
             ProfileStatus::AccountUnavailable);
    QCOMPARE(auth.changePassword(bob.accountId, QStringLiteral("BobPass#2026"),
                                 QStringLiteral("BobNewPass#2026"),
                                 QStringLiteral("BobNewPass#2026")).status,
             ProfileStatus::AccountUnavailable);
    QCOMPARE(auth.changeNickname(999999, QStringLiteral("不存在")).status,
             ProfileStatus::AccountUnavailable);
}

void AuthTest::accountSettingsUiSavesProfileAndLogsOut()
{
    AuthTempDir temp;
    QVERIFY2(temp.isValid(), qPrintable(temp.errorString()));
    const std::unique_ptr<Database> database = openDatabase(temp);
    QVERIFY(database != nullptr);
    AuthService auth(*database);
    QVERIFY(auth.bootstrapAdministrator(QStringLiteral("admin_root"),
                                        QStringLiteral("AdminPass#2026"),
                                        QStringLiteral("AdminPass#2026")).succeeded());
    QVERIFY(auth.registerUser(QStringLiteral("alice_01"), QStringLiteral("AlicePass#2026"),
                              QStringLiteral("AlicePass#2026")).succeeded());

    ApplicationController controller(auth);
    QSignalSpy signedOutSpy(&controller, &ApplicationController::signedOut);
    QSignalSpy profileChangedSpy(&controller, &ApplicationController::profileChanged);
    controller.start();
    LoginWindow *login = controller.loginWindow();
    QVERIFY(login != nullptr);
    QVERIFY(QTest::qWaitForWindowExposed(login));
    login->loginIdEdit()->setText(QStringLiteral("alice_01"));
    login->passwordEdit()->setText(QStringLiteral("AlicePass#2026"));
    QTest::mouseClick(login->userLoginButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() != nullptr, 5000);
    MainWindow *firstMain = controller.mainWindow();
    QPointer<MainWindow> firstMainGuard(firstMain);
    QVERIFY(QTest::qWaitForWindowExposed(firstMain));
    QTest::qWait(80);
    QCOMPARE(controller.activeNickname(), QStringLiteral("alice_01"));
    const qint64 aliceAccountId = controller.activeAccountId();
    QVERIFY(aliceAccountId > 0);

    auto *badge = firstMain->findChild<QPushButton *>(QStringLiteral("userMenuButton"));
    auto *badgeNickname = badge->findChild<QLabel *>(QStringLiteral("userNicknameLabel"));
    auto *badgeRole = badge->findChild<QLabel *>(QStringLiteral("userRoleLabel"));
    QVERIFY(badge->isVisible() && badgeNickname->isVisible() && badgeRole->isVisible());
    QCOMPARE(badgeNickname->text(), QStringLiteral("alice_01"));
    QCOMPARE(badgeRole->text(), QStringLiteral("普通用户"));
    const QPoint badgePosition = badge->mapTo(firstMain, QPoint(0, 0));
    QVERIFY(badgePosition.x() < firstMain->width() / 4);
    QVERIFY(badgePosition.y() > firstMain->height() / 2);
    QVERIFY(badge->accessibleName().contains(QStringLiteral("账户设置")));

    QTest::mouseClick(badge, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.accountSettingsDialog() != nullptr, 2000);
    AccountSettingsDialog *dialog = controller.accountSettingsDialog();
    QTest::qWait(100);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->windowModality(), Qt::WindowModal);
    QVERIFY(firstMain->isVisible());
    QCOMPARE(dialog->profile().loginId, QStringLiteral("alice_01"));
    QCOMPARE(dialog->profile().nickname, QStringLiteral("alice_01"));
    auto *tabs = dialog->findChild<QTabBar *>(QStringLiteral("settingsTabs"));
    auto *pages = dialog->findChild<QStackedWidget *>(QStringLiteral("settingsPages"));
    QVERIFY(tabs != nullptr && pages != nullptr);
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->tabText(0), QStringLiteral("昵称"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("登录密码"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("手机号"));
    QCOMPARE(pages->count(), 3);
    auto *profileName = dialog->findChild<QLabel *>(QStringLiteral("settingsProfileName"));
    auto *profileRole = dialog->findChild<QLabel *>(QStringLiteral("settingsRoleBadge"));
    auto *profileId = dialog->findChild<QLabel *>(QStringLiteral("settingsProfileId"));
    auto *profilePhone = dialog->findChild<QLabel *>(QStringLiteral("settingsProfilePhone"));
    QCOMPARE(profileName->text(), QStringLiteral("alice_01"));
    QCOMPARE(profileRole->text(), QStringLiteral("普通用户"));
    QCOMPARE(profileId->text(), QStringLiteral("登录 ID · alice_01"));
    QCOMPARE(profileId->toolTip(), QStringLiteral("登录 ID · alice_01"));
    QCOMPARE(profilePhone->text(), QStringLiteral("手机号 · 未绑定"));

    auto *nicknameEdit = dialog->findChild<QLineEdit *>(QStringLiteral("settingsNicknameEdit"));
    auto *nicknameMessage = dialog->findChild<QLabel *>(QStringLiteral("settingsNicknameMessage"));
    auto *saveNickname = dialog->findChild<QPushButton *>(QStringLiteral("settingsSaveNicknameButton"));
    QVERIFY(nicknameEdit->isVisible() && saveNickname->isVisible() && nicknameMessage->isVisible());
    QCOMPARE(nicknameEdit->text(), QStringLiteral("alice_01"));
    nicknameEdit->setText(QString(25, QChar(0x4E2D)));
    QTest::mouseClick(saveNickname, Qt::LeftButton);
    QVERIFY(nicknameMessage->text().contains(QStringLiteral("1–24")));
    QCOMPARE(controller.activeNickname(), QStringLiteral("alice_01"));
    nicknameEdit->setText(QStringLiteral("  小艾同学  "));
    QTest::mouseClick(saveNickname, Qt::LeftButton);
    QCOMPARE(nicknameMessage->text(), QStringLiteral("昵称已更新。"));
    QCOMPARE(nicknameEdit->text(), QStringLiteral("小艾同学"));
    QCOMPARE(profileName->text(), QStringLiteral("小艾同学"));
    QCOMPARE(controller.activeNickname(), QStringLiteral("小艾同学"));
    QCOMPARE(badgeNickname->text(), QStringLiteral("小艾同学"));
    QCOMPARE(badgeRole->text(), QStringLiteral("普通用户"));
    QCOMPARE(badge->accessibleName(), QStringLiteral("账户设置：小艾同学（普通用户）"));
    QCOMPARE(profileChangedSpy.count(), 1);

    tabs->setCurrentIndex(1);
    QTest::qWait(20);
    QCOMPARE(pages->currentIndex(), 1);
    auto *currentPassword = dialog->findChild<QLineEdit *>(QStringLiteral("settingsCurrentPasswordEdit"));
    auto *newPassword = dialog->findChild<QLineEdit *>(QStringLiteral("settingsNewPasswordEdit"));
    auto *confirmPassword = dialog->findChild<QLineEdit *>(QStringLiteral("settingsConfirmPasswordEdit"));
    auto *savePassword = dialog->findChild<QPushButton *>(QStringLiteral("settingsSavePasswordButton"));
    auto *passwordMessage = dialog->findChild<QLabel *>(QStringLiteral("settingsPasswordMessage"));
    QVERIFY(savePassword->isVisible());
    QCOMPARE(newPassword->echoMode(), QLineEdit::Password);
    QCOMPARE(confirmPassword->echoMode(), QLineEdit::Password);
    currentPassword->setText(QStringLiteral("WrongPass#2026"));
    newPassword->setText(QStringLiteral("NewAlicePass#2026"));
    confirmPassword->setText(QStringLiteral("NewAlicePass#2026"));
    QTest::mouseClick(savePassword, Qt::LeftButton);
    QCOMPARE(passwordMessage->text(), QStringLiteral("当前密码不正确。"));
    QVERIFY(!currentPassword->text().isEmpty());
    QCOMPARE(profileChangedSpy.count(), 1);
    currentPassword->setText(QStringLiteral("AlicePass#2026"));
    newPassword->setText(QStringLiteral("short"));
    confirmPassword->setText(QStringLiteral("short"));
    QTest::mouseClick(savePassword, Qt::LeftButton);
    QCOMPARE(passwordMessage->text(), QStringLiteral("新密码长度需为 8–128 位。"));
    newPassword->setText(QStringLiteral("NewAlicePass#2026"));
    confirmPassword->setText(QStringLiteral("NewAlicePass#2027"));
    QTest::mouseClick(savePassword, Qt::LeftButton);
    QCOMPARE(passwordMessage->text(), QStringLiteral("两次输入的新密码不一致。"));
    newPassword->setText(QStringLiteral("AlicePass#2026"));
    confirmPassword->setText(QStringLiteral("AlicePass#2026"));
    QTest::mouseClick(savePassword, Qt::LeftButton);
    QCOMPARE(passwordMessage->text(), QStringLiteral("新密码不能与当前密码相同。"));
    QCOMPARE(profileChangedSpy.count(), 1);
    newPassword->setText(QStringLiteral("NewAlicePass#2026"));
    confirmPassword->setText(QStringLiteral("NewAlicePass#2026"));
    QTest::mouseClick(savePassword, Qt::LeftButton);
    QCOMPARE(passwordMessage->text(), QStringLiteral("密码已更新，下次登录请使用新密码。"));
    QCOMPARE(currentPassword->text(), QString());
    QCOMPARE(newPassword->text(), QString());
    QCOMPARE(confirmPassword->text(), QString());
    QCOMPARE(profileChangedSpy.count(), 2);
    QCOMPARE(controller.activeNickname(), QStringLiteral("小艾同学"));

    tabs->setCurrentIndex(2);
    QTest::qWait(20);
    QCOMPARE(pages->currentIndex(), 2);
    auto *phoneEdit = dialog->findChild<QLineEdit *>(QStringLiteral("settingsPhoneEdit"));
    auto *bindPhone = dialog->findChild<QPushButton *>(QStringLiteral("settingsBindPhoneButton"));
    auto *phoneMessage = dialog->findChild<QLabel *>(QStringLiteral("settingsPhoneMessage"));
    auto *phoneStatus = dialog->findChild<QLabel *>(QStringLiteral("settingsPhoneStatus"));
    QVERIFY(bindPhone->isVisible());
    QCOMPARE(bindPhone->text(), QStringLiteral("绑定手机号"));
    QCOMPARE(phoneStatus->text(), QStringLiteral("尚未绑定手机号"));
    phoneEdit->setText(QStringLiteral("12345"));
    QTest::mouseClick(bindPhone, Qt::LeftButton);
    QCOMPARE(phoneMessage->text(), QStringLiteral("请输入有效的 11 位手机号。"));
    QCOMPARE(bindPhone->text(), QStringLiteral("绑定手机号"));
    QCOMPARE(profileChangedSpy.count(), 2);
    phoneEdit->setText(QStringLiteral("13800138000"));
    QTest::mouseClick(bindPhone, Qt::LeftButton);
    QCOMPARE(phoneMessage->text(), QStringLiteral("手机号已绑定。"));
    QCOMPARE(phoneEdit->text(), QString());
    QCOMPARE(bindPhone->text(), QStringLiteral("更新绑定"));
    QCOMPARE(phoneStatus->text(), QStringLiteral("已绑定 138****8000"));
    QCOMPARE(profilePhone->text(), QStringLiteral("手机号 · 138****8000"));
    QCOMPARE(controller.activeNickname(), QStringLiteral("小艾同学"));
    QCOMPARE(profileChangedSpy.count(), 3);
    phoneEdit->setText(QStringLiteral("15812345678"));
    QTest::mouseClick(bindPhone, Qt::LeftButton);
    QCOMPARE(phoneMessage->text(), QStringLiteral("手机号绑定信息已更新。"));
    QCOMPARE(phoneStatus->text(), QStringLiteral("已绑定 158****5678"));
    QCOMPARE(profileChangedSpy.count(), 4);
    QCOMPARE(controller.accountSettingsDialog()->profile().accountId, aliceAccountId);
    QCOMPARE(auth.accountProfile(aliceAccountId)->phoneNumber, QStringLiteral("15812345678"));

    auto *closeDialog = dialog->findChild<QPushButton *>(QStringLiteral("settingsCloseButton"));
    QTest::mouseClick(closeDialog, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.accountSettingsDialog() == nullptr, 2000);
    QVERIFY(firstMain->isVisible());

    QTest::mouseClick(badge, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.accountSettingsDialog() != nullptr, 2000);
    dialog = controller.accountSettingsDialog();
    QTest::qWait(80);
    QCOMPARE(dialog->findChild<QLineEdit *>(QStringLiteral("settingsNicknameEdit"))->text(),
             QStringLiteral("小艾同学"));
    QCOMPARE(dialog->findChild<QLabel *>(QStringLiteral("settingsPhoneStatus"))->text(),
             QStringLiteral("已绑定 158****5678"));
    auto *logout = dialog->findChild<QPushButton *>(QStringLiteral("settingsLogoutButton"));
    QVERIFY(logout->isVisible());
    QTest::mouseClick(logout, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() == nullptr, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(firstMainGuard.isNull(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(controller.accountSettingsDialog() == nullptr, 2000);
    QVERIFY(login->isVisible());
    QCOMPARE(controller.activeLoginId(), QString());
    QCOMPARE(controller.activeNickname(), QString());
    QCOMPARE(controller.activeAccountId(), qint64(-1));
    QCOMPARE(controller.activeRole(), AccountRole::User);
    QCOMPARE(signedOutSpy.count(), 1);
    QCOMPARE(login->loginIdEdit()->text(), QString());
    QCOMPARE(login->passwordEdit()->text(), QString());
    QCOMPARE(login->messageLabel()->text(), QString());

    // The changed password works after logging out, while the old password does not.
    login->loginIdEdit()->setText(QStringLiteral("alice_01"));
    login->passwordEdit()->setText(QStringLiteral("AlicePass#2026"));
    QTest::mouseClick(login->userLoginButton(), Qt::LeftButton);
    QCOMPARE(login->messageLabel()->text(), QStringLiteral("ID或密码错误"));
    QVERIFY(controller.mainWindow() == nullptr);
    login->loginIdEdit()->setText(QStringLiteral("alice_01"));
    login->passwordEdit()->setText(QStringLiteral("NewAlicePass#2026"));
    QTest::mouseClick(login->userLoginButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() != nullptr, 5000);
    MainWindow *secondMain = controller.mainWindow();
    QVERIFY(secondMain != firstMainGuard.data());
    QTest::qWait(80);
    QVERIFY(QTest::qWaitForWindowExposed(secondMain));
    auto *secondBadge = secondMain->findChild<QPushButton *>(QStringLiteral("userMenuButton"));
    QVERIFY(secondBadge != nullptr);
    QCOMPARE(secondBadge->findChild<QLabel *>(QStringLiteral("userNicknameLabel"))->text(),
             QStringLiteral("小艾同学"));
    QCOMPARE(secondBadge->findChild<QLabel *>(QStringLiteral("userRoleLabel"))->text(),
             QStringLiteral("普通用户"));
    QCOMPARE(controller.activeNickname(), QStringLiteral("小艾同学"));
    QCOMPARE(controller.activeAccountId(), aliceAccountId);
    QCOMPARE(auth.accountProfile(aliceAccountId)->phoneNumber, QStringLiteral("15812345678"));

    secondMain->close();
    QTRY_VERIFY_WITH_TIMEOUT(controller.mainWindow() == nullptr, 5000);
    QVERIFY(!login->isVisible());
    login->close();
    QTest::qWait(20);
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLabAuthTests"));
    AuthTest test;
    return QTest::qExec(&test, argc, argv);
}
