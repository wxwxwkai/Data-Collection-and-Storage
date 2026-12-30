#pragma once

#include "storage/account_repository.h"

#include <QString>
#include <QVector>
#include <optional>

namespace pulselab::services {

inline constexpr int kMinimumPasswordLength = 6;
inline constexpr int kMaximumPasswordLength = 128;

enum class AccountRole {
    User,
    Admin
};

enum class AuthStatus {
    Ok,
    InvalidId,
    InvalidPassword,
    PasswordMismatch,
    DuplicateId,
    AdministratorExists,
    AccountNotFound,
    AdministratorProtected,
    InvalidCredentials,
    StorageError
};

struct AuthResult {
    AuthStatus status = AuthStatus::StorageError;
    qint64 accountId = -1;
    QString loginId;
    AccountRole role = AccountRole::User;

    bool succeeded() const { return status == AuthStatus::Ok; }
};

struct AccountProfile {
    qint64 accountId = -1;
    qint64 subjectId = -1;
    QString loginId;
    AccountRole role = AccountRole::User;
    QString nickname;
    QString phoneNumber;
};

enum class ProfileStatus {
    Ok,
    InvalidNickname,
    InvalidPhoneNumber,
    PhoneAlreadyBound,
    CurrentPasswordIncorrect,
    InvalidNewPassword,
    PasswordMismatch,
    PasswordUnchanged,
    AccountUnavailable,
    StorageError
};

struct ProfileResult {
    ProfileStatus status = ProfileStatus::StorageError;
    AccountProfile profile;

    bool succeeded() const { return status == ProfileStatus::Ok; }
};

// 普通用户可直接注册，管理员仅允许首次创建。
class AuthService final {
public:
    explicit AuthService(storage::Database &database);
    bool setWorkspaceAccount(qint64 accountId);

    AuthResult bootstrapAdministrator(const QString &loginId,
                                      const QString &password,
                                      const QString &confirmation);
    AuthResult registerUser(const QString &loginId,
                            const QString &password,
                            const QString &confirmation);
    AuthResult authenticate(const QString &loginId,
                            const QString &password,
                            AccountRole requestedRole);

    /** Current account details for the signed-in user. */
    std::optional<AccountProfile> accountProfile(qint64 accountId) const;
    /** All ordinary accounts, for the administrator's linked-profile view. */
    QVector<AccountProfile> userAccounts() const;
    /** Changes only the self-service display name. */
    ProfileResult changeNickname(qint64 accountId, const QString &nickname);
    /** Requires the current password and stores only a fresh salted hash. */
    ProfileResult changePassword(qint64 accountId, const QString &currentPassword,
                                 const QString &newPassword, const QString &confirmation);
    /** Binds or replaces this local account's contact phone number. */
    ProfileResult bindPhoneNumber(qint64 accountId, const QString &phoneNumber);

    bool hasAdministrator() const;
    bool canBootstrapAdministrator() const;
    qint64 accountCount() const;
    /** Deletes only an ordinary account; its teaching profile stays archived. */
    AuthResult deleteUserAccount(qint64 actingAdministratorId, qint64 targetAccountId);

private:
    AuthResult registerAccount(const QString &loginId, const QString &password,
                               const QString &confirmation, AccountRole role);
    std::optional<storage::AccountRecord> loadAccount(qint64 accountId,
                                                       storage::StorageError *error) const;
    qint64 createOwnedSubject(qint64 accountId, qint64 createdAtUtcMs);
    static AccountProfile profileFromRecord(const storage::AccountRecord &account);
    static bool passwordMatches(const storage::AccountRecord &account, const QString &password);

    storage::Database &m_database;
    storage::AccountRepository m_repository;
};

} // namespace pulselab::services
