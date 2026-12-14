#ifndef AUTH_CREDENTIALS_H
#define AUTH_CREDENTIALS_H

#include <QByteArray>
#include <QString>

namespace game{

namespace CredentialLayout{
    constexpr int fileSize = 64;
    constexpr int signatureOffset = 0;
    constexpr int signatureSize = 4;
    constexpr int versionOffset = 4;
    constexpr int reservedOffset = 6;
    constexpr int saltLengthOffset = 8;
    constexpr int iterationsOffset = 10;
    constexpr int keyLengthOffset = 14;
    constexpr int saltOffset = 16;
    constexpr int saltSize = 16;
    constexpr int derivedKeyOffset = 32;
    constexpr int derivedKeySize = 32;

    constexpr quint16 formatVersion = 1;
    constexpr quint16 reservedValue = 0;
    constexpr quint16 expectedSaltLength = 16;
    constexpr quint32 expectedIterations = 100000;
    constexpr quint16 expectedKeyLength = 32;
} // namespace CredentialLayout

QByteArray generateSalt(int length, QString *error = nullptr);
QByteArray derivePasswordKey(const QString &password, const QByteArray &salt, QString *error = nullptr);
QByteArray encodeCredentials(const QByteArray &salt, const QByteArray &derivedKey, QString *error = nullptr);
bool decodeCredentials(const QByteArray &data, QByteArray *salt, QByteArray *derivedKey, QString *error = nullptr);
bool writeCredentialsFile(const QString &path, const QByteArray &data, QString *error = nullptr);

class Credentials{
public:
    static QString defaultPath();

    explicit Credentials(QString filePath = defaultPath());

    QString filePath() const;
    bool exists() const;

    bool setup(const QString &password, const QString &confirmation, QString *error = nullptr) const;
    bool cancelSetup() const;

    bool validateFile(QString *error = nullptr) const;
    bool isConfigured(QString *error = nullptr) const;
    bool readKeyMaterial(QByteArray *salt, QByteArray *derivedKey, QString *error = nullptr) const;

    bool verifyPassword(const QString &password, bool *matches,
                        QString *error = nullptr) const;

private:
    QString m_filePath;
};

} // namespace game

#endif // AUTH_CREDENTIALS_H
