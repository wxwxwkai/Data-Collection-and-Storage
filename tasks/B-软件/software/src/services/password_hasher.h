#pragma once

#include <QByteArray>
#include <QString>

namespace pulselab::services::password {

// These constants describe the stored format. Qt's Core module supplies both
// HMAC and SHA-256, so no network module or third-party cryptography is needed.
constexpr int kSaltBytes = 16;
constexpr int kHashBytes = 32;
constexpr int kDefaultIterations = 210000;

QString algorithmName();

/** RFC 8018 PBKDF2 using HMAC-SHA-256. Exposed for published-vector testing. */
QByteArray pbkdf2HmacSha256(const QByteArray &password,
                            const QByteArray &salt,
                            int iterations,
                            int outputBytes = kHashBytes);

QByteArray generateSalt();
bool constantTimeEquals(const QByteArray &left, const QByteArray &right);

} // namespace pulselab::services::password
