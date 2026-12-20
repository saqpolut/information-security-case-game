#include "auth/credentials.h"

#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class CredentialsTest : public QObject{
    Q_OBJECT

private slots:
    void createAndLogin();
    void wrongPassword();
    void confirmationMismatch();
    void invalidFiles_data();
    void invalidFiles();
    void missingFileDeniesAccess();
    void failedWritePreservesExisting();
    void saltIsGenerated();
    void decodeWithoutOutputBuffers();
    void readKeyMaterialClearsOutputsOnError();
    void errorContract();
};

namespace{

QByteArray readFileBytes(const QString &path){
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return {};
    }
    return file.readAll();
}

bool writeFileBytes(const QString &path, const QByteArray &bytes){
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)){
        return false;
    }
    return file.write(bytes) == bytes.size();
}

QByteArray mutate(const QByteArray &source, int offset, char value){
    QByteArray result = source;
    result[offset] = value;
    return result;
}

quint8 byteAt(const QByteArray &data, int offset){
    return static_cast<quint8>(data.at(offset));
}

} // namespace

void CredentialsTest::createAndLogin(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    const QString password = QStringLiteral("Пароль-2026");
    QString error;
    QVERIFY2(credentials.setup(password, password, &error), qPrintable(error));
    QVERIFY(credentials.exists());
    QCOMPARE(QFileInfo(path).size(), qint64(game::CredentialLayout::fileSize));

    const QByteArray data = readFileBytes(path);
    QCOMPARE(byteAt(data, 0), quint8('I'));
    QCOMPARE(byteAt(data, 1), quint8('B'));
    QCOMPARE(byteAt(data, 2), quint8('C'));
    QCOMPARE(byteAt(data, 3), quint8('D'));
    QCOMPARE(byteAt(data, 4), quint8(1));
    QCOMPARE(byteAt(data, 5), quint8(0));
    QCOMPARE(byteAt(data, 6), quint8(0));
    QCOMPARE(byteAt(data, 7), quint8(0));
    QCOMPARE(byteAt(data, 8), quint8(16));
    QCOMPARE(byteAt(data, 9), quint8(0));
    QCOMPARE(byteAt(data, 10), quint8(0xA0));
    QCOMPARE(byteAt(data, 11), quint8(0x86));
    QCOMPARE(byteAt(data, 12), quint8(0x01));
    QCOMPARE(byteAt(data, 13), quint8(0));
    QCOMPARE(byteAt(data, 14), quint8(32));
    QCOMPARE(byteAt(data, 15), quint8(0));

    QVERIFY2(credentials.validateFile(&error), qPrintable(error));
    QVERIFY2(credentials.validateFile(&error), qPrintable(error));

    bool matches = false;
    QVERIFY2(credentials.verifyPassword(password, &matches, &error), qPrintable(error));
    QVERIFY(matches);

    matches = false;
    QVERIFY2(credentials.verifyPassword(password, &matches, &error), qPrintable(error));
    QVERIFY(matches);
}

void CredentialsTest::wrongPassword(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::Credentials credentials(directory.filePath(QStringLiteral("credentials.bin")));

    QString error;
    QVERIFY2(credentials.setup(QStringLiteral("Пароль-2026"), QStringLiteral("Пароль-2026"), &error), qPrintable(error));

    bool matches = true;
    QVERIFY2(credentials.verifyPassword(QStringLiteral("Другой пароль"), &matches, &error), qPrintable(error));
    QVERIFY(!matches);
}

void CredentialsTest::confirmationMismatch(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    const QString password = QStringLiteral("Секрет123");
    const QString confirmation = QStringLiteral("Другое456");
    QString error;
    QVERIFY(!credentials.setup(password, confirmation, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!error.contains(password));
    QVERIFY(!error.contains(confirmation));
    QVERIFY(!credentials.exists());
    QVERIFY(!credentials.validateFile(&error));

    QVERIFY2(credentials.setup(password, password, &error), qPrintable(error));
    QVERIFY(credentials.exists());
}

void CredentialsTest::invalidFiles_data(){
    QTest::addColumn<QByteArray>("data");

    const QByteArray valid = game::encodeCredentials(QByteArray(16, '\1'), QByteArray(32, '\2'));
    QVERIFY(!valid.isEmpty());

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("short") << valid.left(63);
    QTest::newRow("long") << valid + '\0';
    QTest::newRow("bad-signature") << mutate(valid, 0, 'X');
    QTest::newRow("bad-version") << mutate(valid, game::CredentialLayout::versionOffset, 2);
    QTest::newRow("bad-reserved") << mutate(valid, game::CredentialLayout::reservedOffset, 1);
    QTest::newRow("bad-salt-length") << mutate(valid, game::CredentialLayout::saltLengthOffset, 15);
    QTest::newRow("bad-iterations") << mutate(valid, game::CredentialLayout::iterationsOffset, 0);
    QTest::newRow("bad-key-length") << mutate(valid, game::CredentialLayout::keyLengthOffset, 31);
}

void CredentialsTest::invalidFiles(){
    QFETCH(QByteArray, data);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    QVERIFY(writeFileBytes(path, data));
    const QByteArray before = readFileBytes(path);

    game::Credentials credentials(path);
    QString error;
    QVERIFY(!credentials.validateFile(&error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!credentials.validateFile(&error));

    bool matches = true;
    QVERIFY(!credentials.verifyPassword(QStringLiteral("любой"), &matches, &error));
    QVERIFY(!matches);
    QCOMPARE(readFileBytes(path), before);
}

void CredentialsTest::missingFileDeniesAccess(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    QString error;
    bool matches = true;
    QVERIFY(!credentials.verifyPassword(QStringLiteral("любой"), &matches, &error));
    QVERIFY(!matches);
    QVERIFY(!error.isEmpty());
    QVERIFY(!credentials.exists());
}

void CredentialsTest::failedWritePreservesExisting(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    QString error;
    QVERIFY2(credentials.setup(QStringLiteral("Пароль-2026"), QStringLiteral("Пароль-2026"), &error), qPrintable(error));
    const QByteArray before = readFileBytes(path);

    QVERIFY(!game::writeCredentialsFile(path, mutate(before, 0, 'X'), &error));
    QCOMPARE(readFileBytes(path), before);

    QVERIFY(!game::writeCredentialsFile(path, before.left(10), &error));
    QCOMPARE(readFileBytes(path), before);

    QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    QVERIFY(!game::writeCredentialsFile(path, before, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(readFileBytes(path), before);
    QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    bool matches = false;
    QVERIFY2(credentials.verifyPassword(QStringLiteral("Пароль-2026"), &matches, &error), qPrintable(error));
    QVERIFY(matches);
}

void CredentialsTest::saltIsGenerated(){
    QTemporaryDir firstDirectory;
    QTemporaryDir secondDirectory;
    QVERIFY(firstDirectory.isValid());
    QVERIFY(secondDirectory.isValid());

    game::Credentials first(firstDirectory.filePath(QStringLiteral("credentials.bin")));
    game::Credentials second(secondDirectory.filePath(QStringLiteral("credentials.bin")));

    const QString password = QStringLiteral("Одинаковый пароль");
    QString error;
    QVERIFY2(first.setup(password, password, &error), qPrintable(error));
    QVERIFY2(second.setup(password, password, &error), qPrintable(error));

    QByteArray firstSalt;
    QByteArray firstKey;
    QByteArray secondSalt;
    QByteArray secondKey;
    QVERIFY2(first.readKeyMaterial(&firstSalt, &firstKey, &error), qPrintable(error));
    QVERIFY2(second.readKeyMaterial(&secondSalt, &secondKey, &error), qPrintable(error));
    QVERIFY(firstSalt != secondSalt);
    QVERIFY(firstKey != secondKey);
}

void CredentialsTest::decodeWithoutOutputBuffers(){
    const QByteArray salt = QByteArray(16, '\1');
    const QByteArray key = QByteArray(32, '\2');
    const QByteArray encoded = game::encodeCredentials(salt, key);
    QVERIFY(!encoded.isEmpty());

    QString error = QStringLiteral("stale");
    QVERIFY(game::decodeCredentials(encoded, nullptr, nullptr, &error));
    QVERIFY(error.isEmpty());

    QByteArray onlySalt = QByteArray("old");
    error = QStringLiteral("stale");
    QVERIFY(game::decodeCredentials(encoded, &onlySalt, nullptr, &error));
    QCOMPARE(onlySalt, salt);
    QVERIFY(error.isEmpty());

    QByteArray onlyKey = QByteArray("old");
    error = QStringLiteral("stale");
    QVERIFY(game::decodeCredentials(encoded, nullptr, &onlyKey, &error));
    QCOMPARE(onlyKey, key);
    QVERIFY(error.isEmpty());
}

void CredentialsTest::readKeyMaterialClearsOutputsOnError(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    QString error;
    QVERIFY2(credentials.setup(QStringLiteral("Пароль-2026"), QStringLiteral("Пароль-2026"), &error), qPrintable(error));

    QByteArray salt = QByteArray("stale-salt");
    QByteArray key = QByteArray("stale-key");
    QVERIFY(!game::Credentials(directory.filePath(QStringLiteral("missing.bin"))).readKeyMaterial(&salt, &key, &error));
    QVERIFY(salt.isEmpty());
    QVERIFY(key.isEmpty());
    QVERIFY(!error.isEmpty());

    QVERIFY(writeFileBytes(path, QByteArray("broken")));
    salt = QByteArray("stale-salt");
    key = QByteArray("stale-key");
    error.clear();
    QVERIFY(!credentials.readKeyMaterial(&salt, &key, &error));
    QVERIFY(salt.isEmpty());
    QVERIFY(key.isEmpty());
    QVERIFY(!error.isEmpty());
}

void CredentialsTest::errorContract(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);

    QString error = QStringLiteral("stale");
    QVERIFY2(credentials.setup(QStringLiteral("Пароль-2026"), QStringLiteral("Пароль-2026"), &error), qPrintable(error));
    QVERIFY(error.isEmpty());

    QByteArray salt;
    QByteArray key;
    error = QStringLiteral("stale");
    QVERIFY2(credentials.readKeyMaterial(&salt, &key, &error), qPrintable(error));
    QVERIFY(error.isEmpty());

    error = QStringLiteral("stale");
    QVERIFY2(credentials.validateFile(&error), qPrintable(error));
    QVERIFY(error.isEmpty());

    QByteArray broken = QByteArray("broken");
    error = QStringLiteral("stale");
    QVERIFY(!game::decodeCredentials(broken, &salt, &key, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(salt.isEmpty());
    QVERIFY(key.isEmpty());

    const QByteArray valid = readFileBytes(path);
    error = QStringLiteral("stale");
    QVERIFY(!game::writeCredentialsFile(path, valid.left(10), &error));
    QVERIFY(!error.isEmpty());
}
QTEST_GUILESS_MAIN(CredentialsTest)
#include "credentials_tests.moc"