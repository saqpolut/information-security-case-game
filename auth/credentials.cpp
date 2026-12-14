#include "credentials.h"

#include "security/dataprotection.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QtCore/QCryptographicHash>
#include <QtNetwork/QPasswordDigestor>

namespace game {

namespace {

bool fail(QString *error, const QString &message)
{
    if (error) {
        *error = message;
    }
    return false;
}

bool constantTimeEquals(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size()) {
        return false;
    }

    unsigned int difference = 0;
    for (int index = 0; index < left.size(); ++index) {
        const unsigned int a = static_cast<unsigned char>(left.at(index));
        const unsigned int b = static_cast<unsigned char>(right.at(index));
        difference |= a ^ b;
    }
    return difference == 0;
}

} // namespace

QByteArray generateSalt(int length, QString *error)
{
    if (length <= 0) {
        fail(error, QStringLiteral("неверная длина соли"));
        return {};
    }

    QByteArray salt;
    salt.reserve(length);
    QRandomGenerator *generator = QRandomGenerator::system();
    for (int index = 0; index < length; ++index) {
        salt.append(static_cast<char>(generator->bounded(256)));
    }
    return salt;
}

QByteArray derivePasswordKey(const QString &password, const QByteArray &salt, QString *error)
{
    if (salt.isEmpty()) {
        fail(error, QStringLiteral("не удалось получить ключ из пароля"));
        return {};
    }

    const QByteArray passwordBytes = password.toUtf8();
    const QByteArray key = QPasswordDigestor::deriveKeyPbkdf2(
                QCryptographicHash::Sha256,
                passwordBytes,
                salt,
                static_cast<int>(CredentialLayout::expectedIterations),
                static_cast<quint64>(CredentialLayout::derivedKeySize));

    if (key.size() != CredentialLayout::derivedKeySize) {
        fail(error, QStringLiteral("не удалось получить ключ из пароля"));
        return {};
    }
    return key;
}

QByteArray encodeCredentials(const QByteArray &salt, const QByteArray &derivedKey,
                             QString *error)
{
    if (salt.size() != CredentialLayout::saltSize
        || derivedKey.size() != CredentialLayout::derivedKeySize) {
        fail(error, QStringLiteral("неверный размер учётных данных"));
        return {};
    }

    QByteArray result;
    result.reserve(CredentialLayout::fileSize);
    QDataStream out(&result, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);

    out.writeRawData("IBCD", CredentialLayout::signatureSize);
    out << CredentialLayout::formatVersion;
    out << CredentialLayout::reservedValue;
    out << CredentialLayout::expectedSaltLength;
    out << CredentialLayout::expectedIterations;
    out << CredentialLayout::expectedKeyLength;
    out.writeRawData(salt.constData(), CredentialLayout::saltSize);
    out.writeRawData(derivedKey.constData(), CredentialLayout::derivedKeySize);

    if (out.status() != QDataStream::Ok || result.size() != CredentialLayout::fileSize) {
        fail(error, QStringLiteral("ошибка записи учётных данных"));
        return {};
    }
    return result;
}

bool decodeCredentials(const QByteArray &data, QByteArray *salt, QByteArray *derivedKey,
                       QString *error)
{
    if (data.size() != CredentialLayout::fileSize) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }

    QDataStream in(data);
    in.setByteOrder(QDataStream::LittleEndian);

    QByteArray rawSignature(CredentialLayout::signatureSize, Qt::Uninitialized);
    in.readRawData(rawSignature.data(), CredentialLayout::signatureSize);
    if (in.status() != QDataStream::Ok || rawSignature != QByteArray("IBCD")) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }

    quint16 version = 0;
    quint16 reserved = 0;
    quint16 saltLength = 0;
    quint32 iterations = 0;
    quint16 keyLength = 0;
    in >> version >> reserved >> saltLength >> iterations >> keyLength;

    if (in.status() != QDataStream::Ok
        || version != CredentialLayout::formatVersion
        || reserved != CredentialLayout::reservedValue
        || saltLength != CredentialLayout::expectedSaltLength
        || iterations != CredentialLayout::expectedIterations
        || keyLength != CredentialLayout::expectedKeyLength) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }

    const QByteArray decodedSalt = data.mid(CredentialLayout::saltOffset,
                                            CredentialLayout::saltSize);
    const QByteArray decodedKey = data.mid(CredentialLayout::derivedKeyOffset,
                                           CredentialLayout::derivedKeySize);
    if (decodedSalt.size() != CredentialLayout::saltSize
        || decodedKey.size() != CredentialLayout::derivedKeySize) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }

    if (salt) {
        *salt = decodedSalt;
    }
    if (derivedKey) {
        *derivedKey = decodedKey;
    }
    return true;
}

bool writeCredentialsFile(const QString &path, const QByteArray &data, QString *error)
{
    QByteArray decodedSalt;
    QByteArray decodedKey;
    if (!decodeCredentials(data, &decodedSalt, &decodedKey, error)) {
        return false;
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(path, &dirError)) {
        return fail(error, dirError);
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        return fail(error, QStringLiteral("не удалось открыть файл учётных данных для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)) {
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    if (out.write(data) != data.size()) {
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи учётных данных"));
    }
    if (!out.commit()) {
        return fail(error, QStringLiteral("не удалось зафиксировать учётные данные"));
    }
    permError.clear();
    if (!ensurePrivateFilePermissions(path, &permError)) {
        if (error) {
            *error = QStringLiteral("Данные сохранены, но не удалось проверить/установить права доступа к файлу: %1")
                     .arg(permError);
        }
        return true;
    }
    if (error) {
        error->clear();
    }
    return true;
}

QString Credentials::defaultPath()
{
    return QDir::current().filePath(QStringLiteral("credentials.bin"));
}

Credentials::Credentials(QString filePath)
    : m_filePath(std::move(filePath))
{
}

QString Credentials::filePath() const
{
    return m_filePath;
}

bool Credentials::exists() const
{
    return QFileInfo::exists(m_filePath);
}

bool Credentials::setup(const QString &password, const QString &confirmation, QString *error) const
{
    if (password != confirmation) {
        return fail(error, QStringLiteral("пароль и подтверждение не совпадают"));
    }
    if (exists()) {
        return fail(error, QStringLiteral("учётные данные уже созданы"));
    }

    const QByteArray salt = generateSalt(CredentialLayout::saltSize, error);
    if (salt.size() != CredentialLayout::saltSize) {
        return false;
    }
    const QByteArray key = derivePasswordKey(password, salt, error);
    if (key.isEmpty()) {
        return false;
    }
    const QByteArray bytes = encodeCredentials(salt, key, error);
    if (bytes.isEmpty()) {
        return false;
    }
    return writeCredentialsFile(m_filePath, bytes, error);
}

bool Credentials::cancelSetup() const
{
    // Временный файл создаётся только внутри setup() и удаляется QSaveFile
    // при отмене, поэтому отмена настройки не оставляет файл на диске.
    return true;
}

bool Credentials::validateFile(QString *error) const
{
    QByteArray salt;
    QByteArray key;
    return readKeyMaterial(&salt, &key, error);
}

bool Credentials::isConfigured(QString *error) const
{
    return validateFile(error);
}

bool Credentials::readKeyMaterial(QByteArray *salt, QByteArray *derivedKey, QString *error) const
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(error, QStringLiteral("учётные данные отсутствуют или недоступны"));
    }
    if (file.size() != CredentialLayout::fileSize) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }

    const QByteArray data = file.read(CredentialLayout::fileSize);
    if (data.size() != CredentialLayout::fileSize || !file.atEnd()) {
        return fail(error, QStringLiteral("файл учётных данных повреждён"));
    }
    return decodeCredentials(data, salt, derivedKey, error);
}

bool Credentials::verifyPassword(const QString &password, bool *matches, QString *error) const
{
    if (!matches) {
        return fail(error, QStringLiteral("не удалось проверить пароль"));
    }
    *matches = false;

    QByteArray salt;
    QByteArray expectedKey;
    if (!readKeyMaterial(&salt, &expectedKey, error)) {
        return false;
    }

    const QByteArray candidateKey = derivePasswordKey(password, salt, error);
    if (candidateKey.isEmpty()) {
        return false;
    }

    *matches = constantTimeEquals(candidateKey, expectedKey);
    return true;
}

} // namespace game
