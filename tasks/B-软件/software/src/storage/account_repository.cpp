#include "storage/account_repository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace pulselab::storage {

namespace {

const QString kAccountColumns = QStringLiteral(
    "id, login_id, role, password_salt, password_hash, kdf_algorithm, kdf_iterations, "
    "is_active, created_at_utc_ms, updated_at_utc_ms, last_login_at_utc_ms, "
    "nickname, phone_number, subject_id");

AccountRecord readAccount(const QSqlQuery &query)
{
    AccountRecord account;
    account.id = query.value(0).toLongLong();
    account.loginId = query.value(1).toString();
    account.role = query.value(2).toString();
    account.passwordSalt = query.value(3).toByteArray();
    account.passwordHash = query.value(4).toByteArray();
    account.kdfAlgorithm = query.value(5).toString();
    account.kdfIterations = query.value(6).toInt();
    account.isActive = query.value(7).toInt() == 1;
    account.createdAtUtcMs = query.value(8).toLongLong();
    account.updatedAtUtcMs = query.value(9).toLongLong();
    if (!query.value(10).isNull()) {
        account.lastLoginAtUtcMs = query.value(10).toLongLong();
    }
    account.nickname = query.value(11).toString();
    account.phoneNumber = query.value(12).toString();
    if (!query.value(13).isNull()) {
        account.subjectId = query.value(13).toLongLong();
    }
    return account;
}

void setQueryError(StorageError *error, const QSqlQuery &query, const QString &context)
{
    if (error) {
        *error = classifySqlError(query.lastError(), context);
    }
}

} // namespace

AccountRepository::AccountRepository(Database &database)
    : m_database(database)
{
}

std::optional<AccountRecord> AccountRepository::accountByLoginId(const QString &loginId,
                                                                 StorageError *error) const
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral("SELECT ") + kAccountColumns
                       + QStringLiteral(" FROM app_users WHERE login_id = ? LIMIT 1"))) {
        setQueryError(error, query, QStringLiteral("prepare account lookup"));
        return std::nullopt;
    }
    query.addBindValue(loginId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("look up account by login id"));
        return std::nullopt;
    }
    if (!query.next()) {
        return std::nullopt;
    }
    return readAccount(query);
}

std::optional<AccountRecord> AccountRepository::accountById(qint64 accountId,
                                                             StorageError *error) const
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral("SELECT ") + kAccountColumns
                       + QStringLiteral(" FROM app_users WHERE id = ? LIMIT 1"))) {
        setQueryError(error, query, QStringLiteral("prepare account lookup by id"));
        return std::nullopt;
    }
    query.addBindValue(accountId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("look up account by id"));
        return std::nullopt;
    }
    if (!query.next()) {
        return std::nullopt;
    }
    return readAccount(query);
}

qint64 AccountRepository::insertAccount(const AccountRecord &account, StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "INSERT INTO app_users "
            "(login_id, role, password_salt, password_hash, kdf_algorithm, kdf_iterations, "
            "is_active, created_at_utc_ms, updated_at_utc_ms, last_login_at_utc_ms, "
            "nickname, phone_number) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"))) {
        setQueryError(error, query, QStringLiteral("prepare account insert"));
        return -1;
    }
    query.addBindValue(account.loginId);
    query.addBindValue(account.role);
    query.addBindValue(account.passwordSalt);
    query.addBindValue(account.passwordHash);
    query.addBindValue(account.kdfAlgorithm);
    query.addBindValue(account.kdfIterations);
    query.addBindValue(account.isActive ? 1 : 0);
    query.addBindValue(account.createdAtUtcMs);
    query.addBindValue(account.updatedAtUtcMs);
    if (account.lastLoginAtUtcMs.has_value()) {
        query.addBindValue(*account.lastLoginAtUtcMs);
    } else {
        query.addBindValue(QVariant(QMetaType::fromType<qint64>()));
    }
    query.addBindValue(account.nickname);
    if (account.phoneNumber.isEmpty()) {
        query.addBindValue(QVariant(QMetaType::fromType<QString>()));
    } else {
        query.addBindValue(account.phoneNumber);
    }
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("insert local account"));
        return -1;
    }
    const qint64 id = query.lastInsertId().toLongLong();
    if (id <= 0) {
        setStorageError(error, QStringLiteral("DB_ROW_NOT_INSERTED"),
                        QStringLiteral("The local account insert did not return a positive id."));
        return -1;
    }
    return id;
}

qint64 AccountRepository::accountCount(StorageError *error) const
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM app_users")) || !query.next()) {
        setQueryError(error, query, QStringLiteral("count local accounts"));
        return -1;
    }
    return query.value(0).toLongLong();
}

qint64 AccountRepository::accountCountByRole(const QString &role, StorageError *error) const
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral("SELECT COUNT(*) FROM app_users WHERE role = ?"))) {
        setQueryError(error, query, QStringLiteral("prepare account count by role"));
        return -1;
    }
    query.addBindValue(role);
    if (!query.exec() || !query.next()) {
        setQueryError(error, query, QStringLiteral("count local accounts by role"));
        return -1;
    }
    return query.value(0).toLongLong();
}

bool AccountRepository::recordSuccessfulLogin(qint64 accountId, qint64 atUtcMs,
                                              StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "UPDATE app_users SET last_login_at_utc_ms = ? WHERE id = ? AND is_active = 1"))) {
        setQueryError(error, query, QStringLiteral("prepare last login update"));
        return false;
    }
    query.addBindValue(atUtcMs);
    query.addBindValue(accountId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("record successful local login"));
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setStorageError(error, QStringLiteral("ACCOUNT_NOT_ACTIVE"),
                        QStringLiteral("The authenticated local account is no longer active."));
        return false;
    }
    return true;
}

bool AccountRepository::updateNickname(qint64 accountId, const QString &nickname,
                                       qint64 atUtcMs, StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "UPDATE app_users SET nickname = ?, updated_at_utc_ms = ? "
            "WHERE id = ? AND is_active = 1"))) {
        setQueryError(error, query, QStringLiteral("prepare nickname update"));
        return false;
    }
    query.addBindValue(nickname);
    query.addBindValue(atUtcMs);
    query.addBindValue(accountId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("update local account nickname"));
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setStorageError(error, QStringLiteral("ACCOUNT_NOT_FOUND"),
                        QStringLiteral("The local account is unavailable."));
        return false;
    }
    return true;
}

bool AccountRepository::updatePasswordCredentials(qint64 accountId, const QByteArray &salt,
                                                   const QByteArray &hash,
                                                   const QString &algorithm, int iterations,
                                                   qint64 atUtcMs, StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "UPDATE app_users SET password_salt = ?, password_hash = ?, kdf_algorithm = ?, "
            "kdf_iterations = ?, updated_at_utc_ms = ? "
            "WHERE id = ? AND is_active = 1"))) {
        setQueryError(error, query, QStringLiteral("prepare password update"));
        return false;
    }
    query.addBindValue(salt);
    query.addBindValue(hash);
    query.addBindValue(algorithm);
    query.addBindValue(iterations);
    query.addBindValue(atUtcMs);
    query.addBindValue(accountId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("update local account password"));
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setStorageError(error, QStringLiteral("ACCOUNT_NOT_FOUND"),
                        QStringLiteral("The local account is unavailable."));
        return false;
    }
    return true;
}

bool AccountRepository::bindPhoneNumber(qint64 accountId, const QString &phoneNumber,
                                        qint64 atUtcMs, StorageError *error)
{
    if (error) {
        *error = StorageError{};
    }
    QSqlQuery query(m_database.connection());
    if (!query.prepare(QStringLiteral(
            "UPDATE app_users SET phone_number = ?, updated_at_utc_ms = ? "
            "WHERE id = ? AND is_active = 1"))) {
        setQueryError(error, query, QStringLiteral("prepare phone binding"));
        return false;
    }
    query.addBindValue(phoneNumber);
    query.addBindValue(atUtcMs);
    query.addBindValue(accountId);
    if (!query.exec()) {
        setQueryError(error, query, QStringLiteral("bind local account phone number"));
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setStorageError(error, QStringLiteral("ACCOUNT_NOT_FOUND"),
                        QStringLiteral("The local account is unavailable."));
        return false;
    }
    return true;
}

} // namespace pulselab::storage
