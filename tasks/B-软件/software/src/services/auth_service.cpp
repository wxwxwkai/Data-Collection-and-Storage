#include "services/auth_service.h"

#include "services/password_hasher.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

namespace pulselab::services {

namespace {

constexpr int kMaximumNicknameCodePoints = 24;

QString storageRole(AccountRole role)
{
    return role == AccountRole::Admin ? QStringLiteral("ADMIN") : QStringLiteral("USER");
}

bool isValidLoginId(const QString &loginId)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_.-]{3,32}$"));
    return pattern.match(loginId).hasMatch();
}

bool isValidNickname(const QString &nickname)
{
    if (nickname.isEmpty() || nickname != nickname.trimmed()) {
        return false;
    }
    const auto codePoints = nickname.toUcs4();
    if (codePoints.size() > kMaximumNicknameCodePoints) {
        return false;
    }
    for (const uint codePoint : codePoints) {
        const QChar::Category category = QChar::category(codePoint);
        if (category == QChar::Other_Control || category == QChar::Other_Format
            || category == QChar::Other_Surrogate || category == QChar::Separator_Line
            || category == QChar::Separator_Paragraph) {
            return false;
        }
    }
    return true;
}

bool isValidPhoneNumber(const QString &phoneNumber)
{
    static const QRegularExpression pattern(QStringLiteral("^1[3-9][0-9]{9}$"));
    return pattern.match(phoneNumber).hasMatch();
}

AuthResult failure(AuthStatus status, const QString &loginId = QString(),
                   AccountRole role = AccountRole::User)
{
    AuthResult result;
    result.status = status;
    result.loginId = loginId;
    result.role = role;
    return result;
}

AuthResult storageFailure()
{
    return failure(AuthStatus::StorageError);
}

} // namespace

AuthService::AuthService(storage::Database &database)
    : m_database(database)
    , m_repository(database)
{
}

bool AuthService::setWorkspaceAccount(qint64 accountId)
{
    QSqlQuery query(m_database.connection());
    query.prepare("UPDATE temp.viewer SET account_id=?");
    query.addBindValue(accountId);
    return query.exec() && query.numRowsAffected() == 1;
}

AuthResult AuthService::bootstrapAdministrator(const QString &loginId,
                                               const QString &password,
                                               const QString &confirmation)
{
    return registerAccount(loginId, password, confirmation, AccountRole::Admin);
}

AuthResult AuthService::registerUser(const QString &loginId,
                                     const QString &password,
                                     const QString &confirmation)
{
    return registerAccount(loginId, password, confirmation, AccountRole::User);
}

AuthResult AuthService::registerAccount(const QString &loginId, const QString &password,
                                        const QString &confirmation, AccountRole role)
{
    const QString normalizedId = loginId.trimmed();
    if (!isValidLoginId(normalizedId)) {
        return failure(AuthStatus::InvalidId, normalizedId, role);
    }
    if (password.size() < kMinimumPasswordLength || password.size() > kMaximumPasswordLength) {
        return failure(AuthStatus::InvalidPassword, normalizedId, role);
    }
    if (password != confirmation) {
        return failure(AuthStatus::PasswordMismatch, normalizedId, role);
    }

    // Check the inexpensive preconditions before paying for the KDF.
    storage::StorageError error;
    if (role == AccountRole::Admin) {
        const qint64 admins = m_repository.accountCountByRole(storageRole(role), &error);
        if (error.isError() || admins < 0) {
            return storageFailure();
        }
        if (admins > 0) {
            return failure(AuthStatus::AdministratorExists, normalizedId, role);
        }
    } else {
        if (m_repository.accountByLoginId(normalizedId, &error).has_value()) {
            return failure(error.isError() ? AuthStatus::StorageError : AuthStatus::DuplicateId,
                           normalizedId, role);
        }
        if (error.isError()) {
            return storageFailure();
        }
    }

    storage::AccountRecord account;
    account.loginId = normalizedId;
    account.role = storageRole(role);
    account.kdfAlgorithm = password::algorithmName();
    account.kdfIterations = password::kDefaultIterations;
    account.passwordSalt = password::generateSalt();
    account.passwordHash = password::pbkdf2HmacSha256(password.toUtf8(),
                                                       account.passwordSalt,
                                                       account.kdfIterations);
    account.isActive = true;
    account.createdAtUtcMs = QDateTime::currentMSecsSinceEpoch();
    account.updatedAtUtcMs = account.createdAtUtcMs;
    account.nickname = normalizedId.left(kMaximumNicknameCodePoints);

    if (!m_database.beginImmediate(&error)) {
        return storageFailure();
    }
    const auto rollback = [this] { m_database.rollback(); };

    // Re-check inside the write transaction. In particular this closes the
    // first-run administrator bootstrap race without trusting the UI.
    if (role == AccountRole::Admin) {
        const qint64 admins = m_repository.accountCountByRole(QStringLiteral("ADMIN"), &error);
        if (error.isError() || admins < 0) {
            rollback();
            return storageFailure();
        }
        if (admins > 0) {
            rollback();
            return failure(AuthStatus::AdministratorExists, normalizedId, role);
        }
    }
    if (m_repository.accountByLoginId(normalizedId, &error).has_value()) {
        rollback();
        return failure(AuthStatus::DuplicateId, normalizedId, role);
    }
    if (error.isError()) {
        rollback();
        return storageFailure();
    }

    const qint64 accountId = m_repository.insertAccount(account, &error);
    if (accountId < 1) {
        rollback();
        if (error.code == QStringLiteral("DB_CONSTRAINT")) {
            return failure(AuthStatus::DuplicateId, normalizedId, role);
        }
        return storageFailure();
    }
    if (role == AccountRole::User) {
        const qint64 subjectId = createOwnedSubject(accountId, account.createdAtUtcMs);
        if (subjectId < 1) {
            rollback();
            return storageFailure();
        }
        QSqlQuery link(m_database.connection());
        if (!link.prepare(QStringLiteral(
                "UPDATE app_users SET subject_id = ? WHERE id = ? AND role = 'USER'"))
            || (link.addBindValue(subjectId), link.addBindValue(accountId), !link.exec())
            || link.numRowsAffected() != 1) {
            rollback();
            return storageFailure();
        }
    }
    if (!m_database.commit(&error)) {
        rollback();
        return storageFailure();
    }

    AuthResult result;
    result.status = AuthStatus::Ok;
    result.accountId = accountId;
    result.loginId = account.loginId;
    result.role = role;
    return result;
}

qint64 AuthService::createOwnedSubject(qint64 accountId, qint64 createdAtUtcMs)
{
    for (int suffix = 0; suffix < 100; ++suffix) {
        QString alias = QStringLiteral("用户%1").arg(accountId, 6, 10, QLatin1Char('0'));
        if (suffix > 0) {
            alias += QStringLiteral("-%1").arg(suffix);
        }
        QSqlQuery query(m_database.connection());
        if (!query.prepare(QStringLiteral(
                "INSERT INTO subjects(alias, is_active, created_at_utc_ms, updated_at_utc_ms, account_owned) "
                "VALUES(?, 1, ?, ?, 1) ON CONFLICT(alias) DO NOTHING"))) {
            return -1;
        }
        query.addBindValue(alias);
        query.addBindValue(createdAtUtcMs);
        query.addBindValue(createdAtUtcMs);
        if (!query.exec()) {
            return -1;
        }
        if (query.numRowsAffected() == 1) {
            return query.lastInsertId().toLongLong();
        }
    }
    return -1;
}

AuthResult AuthService::authenticate(const QString &loginId,
                                     const QString &password,
                                     AccountRole requestedRole)
{
    const QString normalizedId = loginId.trimmed();
    if (!isValidLoginId(normalizedId) || password.isEmpty()) {
        return failure(AuthStatus::InvalidCredentials, normalizedId, requestedRole);
    }

    storage::StorageError error;
    const std::optional<storage::AccountRecord> account =
        m_repository.accountByLoginId(normalizedId, &error);
    if (error.isError()) {
        return storageFailure();
    }

    bool passwordMatches = false;
    if (account.has_value()) {
        if (account->kdfAlgorithm != password::algorithmName()
            || account->passwordSalt.size() != password::kSaltBytes
            || account->passwordHash.size() != password::kHashBytes
            || account->kdfIterations < 1) {
            return storageFailure();
        }
        const QByteArray derived = password::pbkdf2HmacSha256(
            password.toUtf8(), account->passwordSalt, account->kdfIterations);
        passwordMatches = password::constantTimeEquals(derived, account->passwordHash);
    } else {
        // Spend the same KDF work for an unknown ID so response time does not
        // become a simple account-existence oracle.
        const QByteArray unusedSalt(password::kSaltBytes, '\0');
        password::pbkdf2HmacSha256(password.toUtf8(), unusedSalt, password::kDefaultIterations);
    }

    if (!account.has_value() || !passwordMatches || !account->isActive
        || account->role != storageRole(requestedRole)) {
        return failure(AuthStatus::InvalidCredentials, normalizedId, requestedRole);
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_repository.recordSuccessfulLogin(account->id, now, &error)) {
        return storageFailure();
    }

    AuthResult result;
    result.status = AuthStatus::Ok;
    result.accountId = account->id;
    result.loginId = account->loginId;
    result.role = requestedRole;
    return result;
}

std::optional<storage::AccountRecord> AuthService::loadAccount(qint64 accountId,
                                                                storage::StorageError *error) const
{
    return m_repository.accountById(accountId, error);
}

AccountProfile AuthService::profileFromRecord(const storage::AccountRecord &account)
{
    AccountProfile profile;
    profile.accountId = account.id;
    profile.loginId = account.loginId;
    profile.role = account.role == QStringLiteral("ADMIN") ? AccountRole::Admin
                                                           : AccountRole::User;
    profile.nickname = account.nickname;
    profile.phoneNumber = account.phoneNumber;
    profile.subjectId = account.subjectId.value_or(-1);
    return profile;
}

QVector<AccountProfile> AuthService::userAccounts() const
{
    QVector<AccountProfile> result;
    QSqlQuery query(m_database.connection());
    if (!query.exec(QStringLiteral("SELECT id FROM app_users WHERE role = 'USER' AND is_active = 1 ORDER BY id"))) {
        return result;
    }
    while (query.next()) {
        storage::StorageError error;
        const auto account = m_repository.accountById(query.value(0).toLongLong(), &error);
        if (!error.isError() && account.has_value()) {
            result.append(profileFromRecord(*account));
        }
    }
    return result;
}

AuthResult AuthService::deleteUserAccount(qint64 actingAdministratorId, qint64 targetAccountId)
{
    storage::StorageError error;
    if (!m_database.beginImmediate(&error)) {
        return storageFailure();
    }
    const auto rollback = [this] { m_database.rollback(); };
    const auto actor = m_repository.accountById(actingAdministratorId, &error);
    if (error.isError() || !actor.has_value() || !actor->isActive
        || actor->role != QStringLiteral("ADMIN")) {
        rollback();
        return failure(AuthStatus::InvalidCredentials);
    }
    const auto target = m_repository.accountById(targetAccountId, &error);
    if (error.isError()) {
        rollback();
        return storageFailure();
    }
    if (!target.has_value()) {
        rollback();
        return failure(AuthStatus::AccountNotFound);
    }
    if (target->role != QStringLiteral("USER")) {
        rollback();
        return failure(AuthStatus::AdministratorProtected, target->loginId,
                       AccountRole::Admin);
    }
    const qint64 now = qMax(QDateTime::currentMSecsSinceEpoch(), target->updatedAtUtcMs);
    if (target->subjectId.has_value()) {
        QSqlQuery archive(m_database.connection());
        if (!archive.prepare(QStringLiteral(
                "UPDATE subjects SET is_active = 0, updated_at_utc_ms = ? WHERE id = ?"))
            || (archive.addBindValue(now), archive.addBindValue(*target->subjectId),
                !archive.exec())) {
            rollback();
            return storageFailure();
        }
    }
    QSqlQuery erase(m_database.connection());
    if (!erase.prepare(QStringLiteral("DELETE FROM app_users WHERE id = ? AND role = 'USER'"))
        || (erase.addBindValue(targetAccountId), !erase.exec())
        || erase.numRowsAffected() != 1) {
        rollback();
        return storageFailure();
    }
    if (!m_database.commit(&error)) {
        rollback();
        return storageFailure();
    }
    AuthResult result;
    result.status = AuthStatus::Ok;
    result.accountId = targetAccountId;
    result.loginId = target->loginId;
    result.role = AccountRole::User;
    return result;
}

bool AuthService::passwordMatches(const storage::AccountRecord &account, const QString &password)
{
    if (account.kdfAlgorithm != password::algorithmName()
        || account.passwordSalt.size() != password::kSaltBytes
        || account.passwordHash.size() != password::kHashBytes
        || account.kdfIterations < 1) {
        return false;
    }
    const QByteArray derived = password::pbkdf2HmacSha256(
        password.toUtf8(), account.passwordSalt, account.kdfIterations);
    return password::constantTimeEquals(derived, account.passwordHash);
}

std::optional<AccountProfile> AuthService::accountProfile(qint64 accountId) const
{
    storage::StorageError error;
    const auto account = loadAccount(accountId, &error);
    if (error.isError() || !account.has_value()) {
        return std::nullopt;
    }
    return profileFromRecord(*account);
}

ProfileResult AuthService::changeNickname(qint64 accountId, const QString &nickname)
{
    const QString normalized = nickname.trimmed();
    if (!isValidNickname(normalized)) {
        return ProfileResult{ProfileStatus::InvalidNickname, {}};
    }

    storage::StorageError error;
    auto account = loadAccount(accountId, &error);
    if (error.isError()) {
        return ProfileResult{ProfileStatus::StorageError, {}};
    }
    if (!account.has_value() || !account->isActive) {
        return ProfileResult{ProfileStatus::AccountUnavailable, {}};
    }
    if (account->nickname == normalized) {
        return ProfileResult{ProfileStatus::Ok, profileFromRecord(*account)};
    }

    const qint64 now = qMax(QDateTime::currentMSecsSinceEpoch(), account->updatedAtUtcMs);
    if (!m_repository.updateNickname(accountId, normalized, now, &error)) {
        const ProfileStatus status = error.code == QStringLiteral("ACCOUNT_NOT_FOUND")
            ? ProfileStatus::AccountUnavailable : ProfileStatus::StorageError;
        return ProfileResult{status, {}};
    }
    account->nickname = normalized;
    account->updatedAtUtcMs = now;
    return ProfileResult{ProfileStatus::Ok, profileFromRecord(*account)};
}

ProfileResult AuthService::changePassword(qint64 accountId, const QString &currentPassword,
                                          const QString &newPassword,
                                          const QString &confirmation)
{
    if (newPassword.size() < kMinimumPasswordLength
        || newPassword.size() > kMaximumPasswordLength) {
        return ProfileResult{ProfileStatus::InvalidNewPassword, {}};
    }
    if (newPassword != confirmation) {
        return ProfileResult{ProfileStatus::PasswordMismatch, {}};
    }

    storage::StorageError error;
    auto account = loadAccount(accountId, &error);
    if (error.isError()) {
        return ProfileResult{ProfileStatus::StorageError, {}};
    }
    if (!account.has_value() || !account->isActive) {
        return ProfileResult{ProfileStatus::AccountUnavailable, {}};
    }
    if (account->kdfAlgorithm != password::algorithmName()
        || account->passwordSalt.size() != password::kSaltBytes
        || account->passwordHash.size() != password::kHashBytes
        || account->kdfIterations < 1) {
        return ProfileResult{ProfileStatus::StorageError, {}};
    }
    if (!passwordMatches(*account, currentPassword)) {
        return ProfileResult{ProfileStatus::CurrentPasswordIncorrect, {}};
    }
    if (newPassword == currentPassword) {
        return ProfileResult{ProfileStatus::PasswordUnchanged, {}};
    }

    const QByteArray freshSalt = password::generateSalt();
    const QByteArray freshHash = password::pbkdf2HmacSha256(
        newPassword.toUtf8(), freshSalt, password::kDefaultIterations);
    const qint64 now = qMax(QDateTime::currentMSecsSinceEpoch(), account->updatedAtUtcMs);
    if (!m_repository.updatePasswordCredentials(accountId, freshSalt, freshHash,
                                                password::algorithmName(),
                                                password::kDefaultIterations, now, &error)) {
        const ProfileStatus status = error.code == QStringLiteral("ACCOUNT_NOT_FOUND")
            ? ProfileStatus::AccountUnavailable : ProfileStatus::StorageError;
        return ProfileResult{status, {}};
    }
    account->passwordSalt = freshSalt;
    account->passwordHash = freshHash;
    account->kdfAlgorithm = password::algorithmName();
    account->kdfIterations = password::kDefaultIterations;
    account->updatedAtUtcMs = now;
    return ProfileResult{ProfileStatus::Ok, profileFromRecord(*account)};
}

ProfileResult AuthService::bindPhoneNumber(qint64 accountId, const QString &phoneNumber)
{
    const QString normalized = phoneNumber.trimmed();
    if (!isValidPhoneNumber(normalized)) {
        return ProfileResult{ProfileStatus::InvalidPhoneNumber, {}};
    }

    storage::StorageError error;
    auto account = loadAccount(accountId, &error);
    if (error.isError()) {
        return ProfileResult{ProfileStatus::StorageError, {}};
    }
    if (!account.has_value() || !account->isActive) {
        return ProfileResult{ProfileStatus::AccountUnavailable, {}};
    }
    if (account->phoneNumber == normalized) {
        return ProfileResult{ProfileStatus::Ok, profileFromRecord(*account)};
    }

    const qint64 now = qMax(QDateTime::currentMSecsSinceEpoch(), account->updatedAtUtcMs);
    if (!m_repository.bindPhoneNumber(accountId, normalized, now, &error)) {
        ProfileStatus status = ProfileStatus::StorageError;
        if (error.code == QStringLiteral("DB_CONSTRAINT")) {
            status = ProfileStatus::PhoneAlreadyBound;
        } else if (error.code == QStringLiteral("ACCOUNT_NOT_FOUND")) {
            status = ProfileStatus::AccountUnavailable;
        }
        return ProfileResult{status, {}};
    }
    account->phoneNumber = normalized;
    account->updatedAtUtcMs = now;
    return ProfileResult{ProfileStatus::Ok, profileFromRecord(*account)};
}

bool AuthService::canBootstrapAdministrator() const
{
    // 查询失败时不能把未知状态当作尚无管理员。
    storage::StorageError error;
    return m_repository.accountCountByRole(QStringLiteral("ADMIN"), &error) == 0
        && !error.isError();
}

bool AuthService::hasAdministrator() const
{
    storage::StorageError error;
    return m_repository.accountCountByRole(QStringLiteral("ADMIN"), &error) > 0
        && !error.isError();
}

qint64 AuthService::accountCount() const
{
    storage::StorageError error;
    const qint64 count = m_repository.accountCount(&error);
    return error.isError() ? -1 : count;
}

} // namespace pulselab::services
