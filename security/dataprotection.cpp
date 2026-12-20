#include "dataprotection.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QtCore/QCryptographicHash>
#include <QtNetwork/QPasswordDigestor>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <limits>
#include <cstring>

namespace game{

namespace{

PermissionApplyFn g_permissionApplyHook;

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

bool applyPermissions(const QString &path, QFileDevice::Permissions permissions, QString *error){
    if (g_permissionApplyHook){
        return g_permissionApplyHook(path, permissions, error);
    }
    QFile f(path);
    if (!f.exists()){
        return true;
    }
    if (!f.setPermissions(permissions)){
        return fail(error, QStringLiteral("не удалось установить права доступа: %1").arg(path));
    }
    return true;
}

} // namespace

QByteArray DataProtection::deriveDataKey(const QString &password, const QByteArray &credentialsSalt, QString *error){
    if (credentialsSalt.isEmpty()){
        fail(error, QStringLiteral("не удалось подготовить ключ защиты данных"));
        return {};
    }
    const QByteArray domain = QByteArrayLiteral("IB-CASE-DATA-v1");
    QByteArray salt = credentialsSalt;
    salt.append(domain);

    QByteArray key = QPasswordDigestor::deriveKeyPbkdf2(
                QCryptographicHash::Sha256,
                password.toUtf8(),
                salt,
                100000,
                kKeySize);
    clearBytes(&salt);
    if (key.size() != kKeySize){
        clearBytes(&key);
        fail(error, QStringLiteral("не удалось подготовить ключ защиты данных"));
        return {};
    }
    return key;
}

QByteArray DataProtection::encrypt(const QByteArray &plaintext, const QByteArray &key, const QByteArray &aad, QString *error){
    if (key.size() != kKeySize){
        fail(error, QStringLiteral("неверный ключ защиты данных"));
        return {};
    }

    QByteArray nonce(kNonceSize, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(nonce.data()), nonce.size()) != 1){
        fail(error, QStringLiteral("не удалось сгенерировать параметры шифрования"));
        return {};
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx){
        fail(error, QStringLiteral("не удалось инициализировать шифрование"));
        return {};
    }

    QByteArray ciphertext;
    ciphertext.resize(plaintext.size());
    int outLen = 0;
    int totalLen = 0;
    QByteArray tag(kTagSize, 0);
    bool ok = true;

    ok = ok && EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1;
    ok = ok && EVP_EncryptInit_ex(ctx,
                                  nullptr,
                                  nullptr,
                                  reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1;
    if (ok && !aad.isEmpty()){
        ok = EVP_EncryptUpdate(ctx,
                               nullptr,
                               &outLen,
                               reinterpret_cast<const unsigned char *>(aad.constData()),
                               aad.size()) == 1;
    }
    if (ok){
        ok = EVP_EncryptUpdate(ctx,
                               reinterpret_cast<unsigned char *>(ciphertext.data()), &outLen,
                               reinterpret_cast<const unsigned char *>(plaintext.constData()),
                               plaintext.size()) == 1;
        totalLen = outLen;
    }
    if (ok){
        ok = EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(ciphertext.data()) + totalLen, &outLen) == 1;
        totalLen += outLen;
    }
    if (ok){
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tag.size(), reinterpret_cast<unsigned char *>(tag.data())) == 1;
    }

    EVP_CIPHER_CTX_free(ctx);

    if (!ok){
        fail(error, QStringLiteral("не удалось зашифровать данные"));
        return {};
    }
    ciphertext.resize(totalLen);
    return encodeContainer(ciphertext, nonce, tag, error);
}

bool DataProtection::decrypt(const QByteArray &payload, const QByteArray &key, const QByteArray &aad, QByteArray *plaintext, QString *error){
    if (key.size() != kKeySize){
        return fail(error, QStringLiteral("неверный ключ защиты данных"));
    }

    QByteArray nonce;
    QByteArray tag;
    QByteArray ciphertext;
    if (!decodeContainer(payload, &nonce, &tag, &ciphertext, error)){
        return false;
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx){
        return fail(error, QStringLiteral("не удалось инициализировать расшифровку"));
    }

    QByteArray out;
    out.resize(ciphertext.size());
    int outLen = 0;
    int totalLen = 0;
    bool ok = true;

    ok = ok && EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1;
    ok = ok && EVP_DecryptInit_ex(ctx, nullptr, nullptr,
                                  reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1;
    if (ok && !aad.isEmpty()){
        ok = EVP_DecryptUpdate(ctx, nullptr, &outLen,
                               reinterpret_cast<const unsigned char *>(aad.constData()),
                               aad.size()) == 1;
    }
    if (ok){
        ok = EVP_DecryptUpdate(ctx,
                               reinterpret_cast<unsigned char *>(out.data()), &outLen,
                               reinterpret_cast<const unsigned char *>(ciphertext.constData()),
                               ciphertext.size()) == 1;
        totalLen = outLen;
    }
    if (ok){
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tag.size(),
                                 reinterpret_cast<unsigned char *>(tag.data())) == 1;
    }
    const int finalOk = ok ? EVP_DecryptFinal_ex(ctx,
                                reinterpret_cast<unsigned char *>(out.data()) + totalLen,
                                &outLen) : 0;
    EVP_CIPHER_CTX_free(ctx);

    if (!ok || finalOk != 1){
        clearBytes(&out);
        return fail(error, QStringLiteral("не удалось расшифровать данные (неверный пароль или файл повреждён)"));
    }
    totalLen += outLen;
    out.resize(totalLen);
    if (plaintext){
        *plaintext = out;
    }
    return true;
}

static bool readExact(QIODevice &in, char *data, qint64 size, QString *error){
    qint64 total = 0;
    while (total < size){
        const qint64 n = in.read(data + total, size - total);
        if (n < 0){
            return fail(error, QStringLiteral("не удалось прочитать файл защищённых данных"));
        }
        if (n == 0){
            return fail(error, QStringLiteral("зашифрованный файл повреждён"));
        }
        total += n;
    }
    return true;
}

static bool writeAll(QIODevice &out, const char *data, qint64 size, QString *error){
    qint64 total = 0;
    while (total < size){
        const qint64 n = out.write(data + total, size - total);
        if (n <= 0){
            return fail(error, QStringLiteral("не удалось записать временный файл данных"));
        }
        total += n;
    }
    return true;
}

bool DataProtection::decryptToIoDevice(QIODevice &in, qint64 inputSize, const QByteArray &key,
                                       const QByteArray &aad, QIODevice &out, QString *error){
    if (key.size() != kKeySize){
        return fail(error, QStringLiteral("неверный ключ защиты данных"));
    }
    if (inputSize < kContainerHeaderSize){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }

    QByteArray headerBytes(kContainerHeaderSize, Qt::Uninitialized);
    if (!readExact(in, headerBytes.data(), headerBytes.size(), error)){
        return false;
    }

    QDataStream hs(headerBytes);
    hs.setByteOrder(QDataStream::LittleEndian);
    char magic[kMagicSize];
    if (hs.readRawData(magic, kMagicSize) != kMagicSize || QByteArray(magic, kMagicSize) != QByteArray("IBENC1", kMagicSize)){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    quint16 version = 0;
    quint16 reserved = 0;
    quint16 nonceLen = 0;
    quint16 tagLen = 0;
    quint32 payloadLen = 0;
    hs >> version >> reserved >> nonceLen >> tagLen >> payloadLen;
    if (hs.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    if (version != kContainerVersion){
        return fail(error, QStringLiteral("неподдерживаемая версия зашифрованного файла"));
    }
    if (reserved != 0 || nonceLen != kNonceSize || tagLen != kTagSize){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    const qint64 expected = static_cast<qint64>(kContainerHeaderSize) + nonceLen + tagLen + payloadLen;
    if (expected != inputSize){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }

    QByteArray nonce(static_cast<int>(nonceLen), Qt::Uninitialized);
    QByteArray tag(static_cast<int>(tagLen), Qt::Uninitialized);
    if (!readExact(in, nonce.data(), nonce.size(), error)){
        return false;
    }
    if (!readExact(in, tag.data(), tag.size(), error)){
        return false;
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx){
        return fail(error, QStringLiteral("не удалось инициализировать расшифровку"));
    }

    int outLen = 0;
    bool ok = true;
    ok = ok && EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1;
    ok = ok && EVP_DecryptInit_ex(ctx, nullptr, nullptr,
                                  reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1;
    if (ok && !aad.isEmpty()){
        ok = EVP_DecryptUpdate(ctx, nullptr, &outLen,
                               reinterpret_cast<const unsigned char *>(aad.constData()),
                               aad.size()) == 1;
    }

    qint64 remaining = static_cast<qint64>(payloadLen);
    QByteArray inBuf(64 * 1024, Qt::Uninitialized);
    QByteArray outBuf(static_cast<int>(inBuf.size()) + 16, Qt::Uninitialized);
    while (ok && remaining > 0){
        const int chunk = static_cast<int>(qMin<qint64>(inBuf.size(), remaining));
        if (!readExact(in, inBuf.data(), chunk, error)){
            EVP_CIPHER_CTX_free(ctx);
            return false;
        }
        ok = EVP_DecryptUpdate(ctx,
                               reinterpret_cast<unsigned char *>(outBuf.data()), &outLen,
                               reinterpret_cast<const unsigned char *>(inBuf.constData()),
                               chunk) == 1;
        if (ok && outLen > 0){
            if (!writeAll(out, outBuf.constData(), outLen, error)){
                EVP_CIPHER_CTX_free(ctx);
                return false;
            }
        }
        remaining -= chunk;
    }

    if (ok){
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tag.size(), reinterpret_cast<unsigned char *>(tag.data())) == 1;
    }
    const int finalOk = ok ? EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(outBuf.data()), &outLen) : 0;
    EVP_CIPHER_CTX_free(ctx);

    if (!ok || finalOk != 1){
        return fail(error, QStringLiteral("не удалось расшифровать данные (неверный пароль или файл повреждён)"));
    }
    if (outLen > 0 && !writeAll(out, outBuf.constData(), outLen, error)){
        return false;
    }
    return true;
}

bool DataProtection::isEncryptedContainer(const QByteArray &data){
    return data.startsWith(QByteArray("IBENC1", kMagicSize));
}

QByteArray DataProtection::encodeContainer(const QByteArray &ciphertext, const QByteArray &nonce, const QByteArray &tag, QString *error){
    if (nonce.size() != kNonceSize || tag.size() != kTagSize){
        fail(error, QStringLiteral("неверные параметры зашифрованного контейнера"));
        return {};
    }
    if (ciphertext.size() < 0 || static_cast<quint64>(ciphertext.size()) > std::numeric_limits<quint32>::max()){
        fail(error, QStringLiteral("слишком большой зашифрованный payload"));
        return {};
    }

    QByteArray result;
    QDataStream out(&result, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("IBENC1", kMagicSize);
    out << kContainerVersion;
    out << static_cast<quint16>(0);
    out << static_cast<quint16>(nonce.size());
    out << static_cast<quint16>(tag.size());
    out << static_cast<quint32>(ciphertext.size());
    out.writeRawData(nonce.constData(), nonce.size());
    out.writeRawData(tag.constData(), tag.size());
    out.writeRawData(ciphertext.constData(), ciphertext.size());
    if (out.status() != QDataStream::Ok){
        fail(error, QStringLiteral("не удалось сформировать зашифрованный контейнер"));
        return {};
    }
    return result;
}

bool DataProtection::decodeContainer(const QByteArray &data, QByteArray *nonce, QByteArray *tag, QByteArray *ciphertext, QString *error){
    const int headerSize = kMagicSize + 2 + 2 + 2 + 2 + 4;
    if (data.size() < headerSize){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }

    QDataStream in(data);
    in.setByteOrder(QDataStream::LittleEndian);
    char magic[kMagicSize];
    if (in.readRawData(magic, kMagicSize) != kMagicSize || QByteArray(magic, kMagicSize) != QByteArray("IBENC1", kMagicSize)){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    quint16 version = 0;
    quint16 reserved = 0;
    quint16 nonceLen = 0;
    quint16 tagLen = 0;
    quint32 payloadLen = 0;
    in >> version >> reserved >> nonceLen >> tagLen >> payloadLen;
    if (in.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    if (version != kContainerVersion){
        return fail(error, QStringLiteral("неподдерживаемая версия зашифрованного файла"));
    }
    if (reserved != 0 || nonceLen != kNonceSize || tagLen != kTagSize){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    const qint64 expected = static_cast<qint64>(headerSize) + nonceLen + tagLen + payloadLen;
    if (expected != data.size()){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }

    QByteArray n(nonceLen, Qt::Uninitialized);
    QByteArray t(tagLen, Qt::Uninitialized);
    QByteArray c(static_cast<int>(payloadLen), Qt::Uninitialized);
    if (in.readRawData(n.data(), n.size()) != n.size()
        || in.readRawData(t.data(), t.size()) != t.size()
        || in.readRawData(c.data(), c.size()) != c.size()){
        return fail(error, QStringLiteral("зашифрованный файл повреждён"));
    }
    if (nonce) *nonce = n;
    if (tag) *tag = t;
    if (ciphertext) *ciphertext = c;
    return true;
}

bool DataProtection::encryptToFile(const QString &path, const QByteArray &plaintext,
                                   const QByteArray &key, const QByteArray &aad,
                                   QString *error){
    const QByteArray payload = encrypt(plaintext, key, aad, error);
    if (payload.isEmpty()){
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл для записи защищённых данных"));
    }
    if (out.write(payload) != payload.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось записать защищённые данные"));
    }
    if (!out.commit()){
        return fail(error, QStringLiteral("не удалось зафиксировать защищённые данные"));
    }
    ensurePrivateFilePermissions(path, nullptr);
    return true;
}

bool DataProtection::decryptFromFile(const QString &path, const QByteArray &key,
                                     const QByteArray &aad, QByteArray *plaintext,
                                     QString *error){
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл защищённых данных"));
    }
    if (file.size() > kMaxProtectedFileBytes){
        return fail(error, QStringLiteral("файл защищённых данных превышает допустимый размер (%1 байт)")
                              .arg(static_cast<qint64>(kMaxProtectedFileBytes)));
    }
    const QByteArray payload = file.readAll();
    if (file.error() != QFileDevice::NoError){
        return fail(error, QStringLiteral("не удалось прочитать файл защищённых данных"));
    }
    return decrypt(payload, key, aad, plaintext, error);
}

bool DataProtection::decryptFileToFile(const QString &encryptedPath, const QByteArray &key,
                                       const QByteArray &aad, const QString &plainOutputPath,
                                       QString *error)
{
    QFile in(encryptedPath);
    if (!in.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл базы для чтения"));
    }
    if (in.size() > kMaxProtectedFileBytes){
        return fail(error, QStringLiteral("файл защищённых данных превышает допустимый размер (%1 байт)")
                              .arg(static_cast<qint64>(kMaxProtectedFileBytes)));
    }
    QSaveFile out(plainOutputPath);
    if (!out.open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)){
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    if (!decryptToIoDevice(in, in.size(), key, aad, out, error)){
        out.cancelWriting();
        return false;
    }
    if (!out.commit()){
        return fail(error, QStringLiteral("не удалось зафиксировать временный файл данных"));
    }
    ensurePrivateFilePermissions(plainOutputPath, nullptr);
    return true;
}

bool DataProtection::encryptFileToFile(const QString &plainInputPath, const QByteArray &key,
                                       const QByteArray &aad, const QString &encryptedOutputPath,
                                       QString *error){
    if (key.size() != kKeySize){
        return fail(error, QStringLiteral("неверный ключ защиты данных"));
    }
    QFile in(plainInputPath);
    if (!in.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл данных"));
    }
    const qint64 plainSize = in.size();
    if (plainSize < 0 || static_cast<quint64>(plainSize) > std::numeric_limits<quint32>::max()){
        return fail(error, QStringLiteral("слишком большой зашифрованный payload"));
    }

    QByteArray nonce(kNonceSize, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(nonce.data()), nonce.size()) != 1){
        return fail(error, QStringLiteral("не удалось сгенерировать параметры шифрования"));
    }

    QSaveFile out(encryptedOutputPath);
    if (!out.open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)){
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }

    QByteArray header;
    QDataStream hs(&header, QIODevice::WriteOnly);
    hs.setByteOrder(QDataStream::LittleEndian);
    hs.writeRawData("IBENC1", kMagicSize);
    hs << kContainerVersion;
    hs << static_cast<quint16>(0);
    hs << static_cast<quint16>(nonce.size());
    hs << static_cast<quint16>(kTagSize);
    hs << static_cast<quint32>(plainSize);
    if (hs.status() != QDataStream::Ok || header.size() != kContainerHeaderSize){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось сформировать зашифрованный контейнер"));
    }
    if (out.write(header) != header.size() || out.write(nonce) != nonce.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось записать защищённые данные"));
    }
    const qint64 tagOffset = header.size() + nonce.size();
    QByteArray zeroTag(kTagSize, Qt::Uninitialized);
    std::memset(zeroTag.data(), 0, static_cast<size_t>(zeroTag.size()));
    if (out.write(zeroTag) != zeroTag.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось записать защищённые данные"));
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось инициализировать шифрование"));
    }

    int outLen = 0;
    bool ok = true;
    ok = ok && EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1;
    ok = ok && EVP_EncryptInit_ex(ctx, nullptr, nullptr,
                                  reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1;
    if (ok && !aad.isEmpty()){
        ok = EVP_EncryptUpdate(ctx, nullptr, &outLen,
                               reinterpret_cast<const unsigned char *>(aad.constData()),
                               aad.size()) == 1;
    }

    QByteArray inBuf(64 * 1024, Qt::Uninitialized);
    QByteArray outBuf(static_cast<int>(inBuf.size()) + 16, Qt::Uninitialized);
    qint64 remaining = plainSize;
    while (ok && remaining > 0){
        const int chunk = static_cast<int>(qMin<qint64>(inBuf.size(), remaining));
        const qint64 n = in.read(inBuf.data(), chunk);
        if (n != chunk){
            ok = false;
            fail(error, QStringLiteral("не удалось прочитать временный файл данных"));
            break;
        }
        ok = EVP_EncryptUpdate(ctx,
                               reinterpret_cast<unsigned char *>(outBuf.data()), &outLen,
                               reinterpret_cast<const unsigned char *>(inBuf.constData()),
                               chunk) == 1;
        if (ok && outLen > 0){
            if (out.write(outBuf.constData(), outLen) != outLen){
                ok = false;
                fail(error, QStringLiteral("не удалось записать защищённые данные"));
                break;
            }
        }
        remaining -= chunk;
    }

    QByteArray tag(kTagSize, 0);
    if (ok){
        ok = EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(outBuf.data()), &outLen) == 1;
        if (ok && outLen > 0){
            if (out.write(outBuf.constData(), outLen) != outLen) {
                ok = false;
                fail(error, QStringLiteral("не удалось записать защищённые данные"));
            }
        }
    }
    if (ok){
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tag.size(), reinterpret_cast<unsigned char *>(tag.data())) == 1;
    }
    EVP_CIPHER_CTX_free(ctx);

    if (!ok) {
        out.cancelWriting();
        if (error && error->isEmpty()){
            *error = QStringLiteral("не удалось зашифровать данные");
        }
        return false;
    }
    if (!out.seek(tagOffset) || out.write(tag) != tag.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось записать защищённые данные"));
    }
    if (!out.commit()){
        return fail(error, QStringLiteral("не удалось зафиксировать защищённые данные"));
    }
    QString postPermError;
    if (!ensurePrivateFilePermissions(encryptedOutputPath, &postPermError)){
        if (error){
            *error = QStringLiteral("Данные сохранены, но не удалось проверить/установить права доступа к файлу: %1").arg(postPermError);
        }
        return true;
    }
    if (error){
        error->clear();
    }
    return true;
}

void DataProtection::clearBytes(QByteArray *bytes){
    if (!bytes){
        return;
    }
    if (!bytes->isEmpty()){
        volatile char *p = bytes->data();
        for (int i = 0; i < bytes->size(); ++i){
            p[i] = 0;
        }
    }
    bytes->clear();
}

bool ensurePrivateDirectory(const QString &path, QString *error){
    QDir dir(path);
    const bool existed = dir.exists();
    if (!existed){
        if (!dir.mkpath(QStringLiteral("."))){
            return fail(error, QStringLiteral("не удалось создать каталог данных"));
        }
#ifdef Q_OS_UNIX
        const QFileDevice::Permissions perms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        if (!applyPermissions(dir.absolutePath(), perms, error)){
            if (error && error->isEmpty()){
                *error = QStringLiteral("не удалось установить права доступа к каталогу данных");
            }
            return false;
        }
#else
        Q_UNUSED(dir);
#endif
    }
    return true;
}

bool ensurePrivateFilePermissions(const QString &path, QString *error){
#ifdef Q_OS_UNIX
    QFileInfo info(path);
    if (!info.exists()){
        return true;
    }
    const QFileDevice::Permissions perms = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (!applyPermissions(path, perms, error)){
        if (error && error->isEmpty()){
            *error = QStringLiteral("не удалось установить права доступа к файлу данных");
        }
        return false;
    }
#else
    Q_UNUSED(path);
    Q_UNUSED(error);
#endif
    return true;
}

bool ensurePrivatePermissionsForSaveFile(::QSaveFile &file, QString *error){
#ifdef Q_OS_UNIX
    const QFileDevice::Permissions perms = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (g_permissionApplyHook){
        const QString marker = file.fileName() + QStringLiteral(".qsave.tmp");
        return g_permissionApplyHook(marker, perms, error);
    }
    if (!file.setPermissions(perms)){
        return fail(error, QStringLiteral("не удалось установить права доступа к временному файлу данных"));
    }
#else
    Q_UNUSED(file);
    Q_UNUSED(error);
#endif
    return true;
}

bool ensurePrivateParentDirectory(const QString &filePath, QString *error){
    const QString dirPath = QFileInfo(filePath).absolutePath();
    if (dirPath.isEmpty()){
        return true;
    }
    return ensurePrivateDirectory(dirPath, error);
}

void setPermissionApplyHookForTests(PermissionApplyFn hook){
    g_permissionApplyHook = std::move(hook);
}

void resetPermissionApplyHookForTests(){
    g_permissionApplyHook = {};
}

} // namespace game