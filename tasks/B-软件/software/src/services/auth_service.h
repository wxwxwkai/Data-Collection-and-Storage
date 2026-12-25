#pragma once

#include "storage/account_repository.h"

#include <QString>
#include <optional>

namespace pulselab::services {

enum class AccountRole {
    User,
    Admin
};

enum class AuthStatus {
    Ok,
    SetupRequired,
    InvalidId,
    InvalidPassword,
    PasswordMismatch,
    DuplicateId,
    AdministratorExists,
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

/**
 * Local-only application accounts. Bootstrap creates the first administrator;
 * thereafter users can self-register, but self-registration can never create
 * another administrator. Both roles reach the same teaching workspace.
 */
class AuthService final {
public:
    explicit AuthService(storage::Database &database);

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
    /** Changes only the self-service display name. */
    ProfileResult changeNickname(qint64 accountId, const QString &nickname);
    /** Requires the current password and stores only a fresh salted hash. */
    ProfileResult changePassword(qint64 accountId, const QString &currentPassword,
                                 const QString &newPassword, const QString &confirmation);
    /** Binds or replaces this local account's contact phone number. */
    ProfileResult bindPhoneNumber(qint64 accountId, const QString &phoneNumber);

    bool hasAdministrator() const;
    qint64 accountCount() const;

private:
    AuthResult registerAccount(const QString &loginId, const QString &password,
                               const QString &confirmation, AccountRole role);
    std::optional<storage::AccountRecord> loadAccount(qint64 accountId,
                                                       storage::StorageError *error) const;
    static AccountProfile profileFromRecord(const storage::AccountRecord &account);
    static bool passwordMatches(const storage::AccountRecord &account, const QString &password);

    storage::Database &m_database;
    storage::AccountRepository m_repository;
};

} // namespace pulselab::services
