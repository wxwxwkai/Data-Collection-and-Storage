#include "services/password_hasher.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>

#include <algorithm>
#include <cstring>

namespace pulselab::services::password {

QString algorithmName()
{
    return QStringLiteral("PBKDF2-HMAC-SHA256");
}

QByteArray pbkdf2HmacSha256(const QByteArray &password,
                            const QByteArray &salt,
                            int iterations,
                            int outputBytes)
{
    if (iterations < 1 || outputBytes < 1) {
        return {};
    }

    QByteArray derived;
    derived.reserve(outputBytes);
    QMessageAuthenticationCode hmac(QCryptographicHash::Sha256, password);
    quint32 blockNumber = 1;
    while (derived.size() < outputBytes) {
        const char counter[4] = {
            static_cast<char>((blockNumber >> 24) & 0xff),
            static_cast<char>((blockNumber >> 16) & 0xff),
            static_cast<char>((blockNumber >> 8) & 0xff),
            static_cast<char>(blockNumber & 0xff)
        };
        hmac.reset();
        hmac.setKey(password);
        hmac.addData(salt);
        hmac.addData(counter, sizeof(counter));
        QByteArray u = hmac.result();
        QByteArray block = u;
        for (int round = 1; round < iterations; ++round) {
            hmac.reset();
            hmac.setKey(password);
            hmac.addData(u);
            u = hmac.result();
            for (int i = 0; i < block.size(); ++i) {
                block[i] = static_cast<char>(block.at(i) ^ u.at(i));
            }
        }
        derived.append(block);
        ++blockNumber;
    }
    derived.truncate(outputBytes);
    return derived;
}

QByteArray generateSalt()
{
    QByteArray salt(kSaltBytes, '\0');
    const quint64 first = QRandomGenerator::system()->generate64();
    const quint64 second = QRandomGenerator::system()->generate64();
    std::memcpy(salt.data(), &first, sizeof(first));
    std::memcpy(salt.data() + sizeof(first), &second, sizeof(second));
    return salt;
}

bool constantTimeEquals(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype i = 0; i < left.size(); ++i) {
        difference |= static_cast<unsigned char>(
            static_cast<unsigned char>(left.at(i)) ^ static_cast<unsigned char>(right.at(i)));
    }
    return difference == 0;
}

} // namespace pulselab::services::password
