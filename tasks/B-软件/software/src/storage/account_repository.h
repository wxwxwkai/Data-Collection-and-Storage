#pragma once

#include "storage/database.h"

#include <QByteArray>
#include <QString>

#include <optional>

namespace pulselab::storage {

/**
 * One row of the application's local account table. These credentials are
 * unrelated to teaching subjects. Only the salted password result is stored.
 */
struct AccountRecord {
    qint64 id = -1;
    QString loginId;
    QString role;                  // USER | ADMIN
    QByteArray passwordSalt;       // 16 random bytes
    QByteArray passwordHash;       // 32-byte PBKDF2-HMAC-SHA256 result
    QString kdfAlgorithm;          // PBKDF2-HMAC-SHA256
    int kdfIterations = 0;
    bool isActive = true;
    qint64 createdAtUtcMs = 0;
    qint64 updatedAtUtcMs = 0;
    std::optional<qint64> lastLoginAtUtcMs;
    QString nickname;              // 1..24 user-visible characters
    QString phoneNumber;           // empty when no phone is bound
    std::optional<qint64> subjectId; // one owned teaching profile for USER
};

/**
 * Persistence for local application accounts. Each method is one atomic SQL
 * statement; callers that need check-then-insert atomicity wrap it in
 * Database::beginImmediate/commit as AuthService does.
 */
class AccountRepository {
public:
    explicit AccountRepository(Database &database);

    std::optional<AccountRecord> accountByLoginId(const QString &loginId,
                                                  StorageError *error = nullptr) const;
    std::optional<AccountRecord> accountById(qint64 accountId,
                                             StorageError *error = nullptr) const;
    /** Case-insensitive login_id lookup is performed by the column collation. */
    qint64 insertAccount(const AccountRecord &account, StorageError *error = nullptr);
    /** Returns -1 and sets error on failure. */
    qint64 accountCount(StorageError *error = nullptr) const;
    /** Returns -1 and sets error on failure. */
    qint64 accountCountByRole(const QString &role, StorageError *error = nullptr) const;
    bool recordSuccessfulLogin(qint64 accountId, qint64 atUtcMs,
                               StorageError *error = nullptr);
    bool updateNickname(qint64 accountId, const QString &nickname, qint64 atUtcMs,
                        StorageError *error = nullptr);
    bool updatePasswordCredentials(qint64 accountId, const QByteArray &salt,
                                   const QByteArray &hash, const QString &algorithm,
                                   int iterations, qint64 atUtcMs,
                                   StorageError *error = nullptr);
    bool bindPhoneNumber(qint64 accountId, const QString &phoneNumber, qint64 atUtcMs,
                         StorageError *error = nullptr);

private:
    Database &m_database;
};

} // namespace pulselab::storage
