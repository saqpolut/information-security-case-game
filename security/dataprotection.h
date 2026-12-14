#ifndef SECURITY_DATAPROTECTION_H
#define SECURITY_DATAPROTECTION_H

#include <QByteArray>
#include <QFileDevice>
#include <QString>

#include <functional>

class QSaveFile;

namespace game {

class DataProtection
{
public:
    static constexpr int kKeySize = 32;
    static constexpr int kNonceSize = 12;
    static constexpr int kTagSize = 16;
    static constexpr quint16 kContainerVersion = 1;
    static constexpr int kMagicSize = 6;
    static constexpr int kContainerHeaderSize = kMagicSize + 2 + 2 + 2 + 2 + 4;
    static constexpr int kContainerOverhead = kContainerHeaderSize + kNonceSize + kTagSize;
    static constexpr qint64 kMaxProtectedFileBytes = 32 * 1024 * 1024; // 32 MiB

    static QByteArray deriveDataKey(const QString &password, const QByteArray &credentialsSalt, QString *error = nullptr);

    static QByteArray encrypt(const QByteArray &plaintext, const QByteArray &key, const QByteArray &aad, QString *error = nullptr);
    static bool decrypt(const QByteArray &payload, const QByteArray &key, const QByteArray &aad, QByteArray *plaintext, QString *error = nullptr);

    static bool isEncryptedContainer(const QByteArray &data);

    static QByteArray encodeContainer(const QByteArray &ciphertext, const QByteArray &nonce, const QByteArray &tag, QString *error = nullptr);
    static bool decodeContainer(const QByteArray &data, QByteArray *nonce, QByteArray *tag, QByteArray *ciphertext, QString *error = nullptr);

    static bool encryptToFile(const QString &path, const QByteArray &plaintext, const QByteArray &key, const QByteArray &aad, QString *error = nullptr);
    static bool decryptFromFile(const QString &path, const QByteArray &key, const QByteArray &aad, QByteArray *plaintext, QString *error = nullptr);

    static bool decryptToIoDevice(QIODevice &in, qint64 inputSize, const QByteArray &key, const QByteArray &aad, QIODevice &out, QString *error = nullptr);
    static bool decryptFileToFile(const QString &encryptedPath, const QByteArray &key, const QByteArray &aad, const QString &plainOutputPath, QString *error = nullptr);
    static bool encryptFileToFile(const QString &plainInputPath, const QByteArray &key, const QByteArray &aad, const QString &encryptedOutputPath, QString *error = nullptr);

    static void clearBytes(QByteArray *bytes);
};

bool ensurePrivateDirectory(const QString &path, QString *error = nullptr);
bool ensurePrivateFilePermissions(const QString &path, QString *error = nullptr);
bool ensurePrivateParentDirectory(const QString &filePath, QString *error = nullptr);
bool ensurePrivatePermissionsForSaveFile(::QSaveFile &file, QString *error = nullptr);

using PermissionApplyFn = std::function<bool(const QString &path, QFileDevice::Permissions permissions, QString *error)>;
void setPermissionApplyHookForTests(PermissionApplyFn hook);
void resetPermissionApplyHookForTests();

} // namespace game

#endif // SECURITY_DATAPROTECTION_H