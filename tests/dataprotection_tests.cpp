#include "security/dataprotection.h"
#include "security/sensitivebytes.h"
#include "auth/authflow.h"
#include "auth/credentials.h"
#include "storage/casestore.h"
#include "storage/selectedstore.h"
#include "core/models.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <array>

using namespace game;

namespace {

CaseRecord makeCase(const QString &key, quint8 difficulty = 2)
{
    CaseRecord r;
    r.key = key;
    r.title = QStringLiteral("Title");
    r.theme = QStringLiteral("Theme");
    r.difficulty = difficulty;
    r.situation = QStringLiteral("Situation");
    r.stageCount = 3;
    for (int s = 0; s < 3; ++s) {
        r.stages[s].text = QStringLiteral("Stage %1").arg(s + 1);
        for (int o = 0; o < 3; ++o) {
            r.stages[s].options[o].text = QStringLiteral("Option %1-%2").arg(s + 1).arg(o + 1);
            r.stages[s].options[o].points = static_cast<qint16>((o == 0) ? 10 : -5);
            r.stages[s].options[o].consequence = QStringLiteral("Consequence %1-%2").arg(s + 1).arg(o + 1);
            r.stages[s].options[o].explanation = QStringLiteral("Explanation %1-%2").arg(s + 1).arg(o + 1);
        }
    }
    r.progress = Progress{};
    return r;
}

QByteArray makeKey(const QString &password, const QByteArray &salt)
{
    QString err;
    const QByteArray key = DataProtection::deriveDataKey(password, salt, &err);
    return key;
}

} // namespace

class DataProtectionTest : public QObject
{
    Q_OBJECT

private slots:
    void encryptDecryptRoundTrip();
    void decryptFailsOnWrongKey();
    void decryptFailsOnTamperedData();
    void decryptFailsOnCorruptHeaderUnsupportedVersionAndTruncated();
    void legacyPlainCaseStoreIsReadableAndNotAutoMigrated();
    void encryptedCaseStoreRoundTripAndNoPlainAnswersOnDisk();
    void linuxPermissionsForNewFiles();
    void realStorePathCreatesPrivateDirectoryForNewFile();
    void existingDirectoryPermissionsAreNotChanged();
    void permissionFailureAfterCommitReportsSavedButWarns();
    void permissionFailureBeforeWriteLeavesExistingFileUnchanged();
    void sensitiveBytesClearsOwnedBufferWithoutTouchingOtherCopy();
    void authFlowClearsKeyOnWrongPasswordAndCancel();
    void decryptFromFileRejectsOversizedFileBeforeRead();
};

void DataProtectionTest::encryptDecryptRoundTrip()
{
    const QByteArray key = QByteArray(32, 'k');
    const QByteArray plain = QByteArray("secret payload");
    QString error;
    const QByteArray enc = DataProtection::encrypt(plain, key, QByteArray("aad"), &error);
    QVERIFY2(!enc.isEmpty(), qPrintable(error));
    QVERIFY(DataProtection::isEncryptedContainer(enc));
    QVERIFY(enc != plain);

    QByteArray out;
    QVERIFY2(DataProtection::decrypt(enc, key, QByteArray("aad"), &out, &error), qPrintable(error));
    QCOMPARE(out, plain);
}

void DataProtectionTest::decryptFailsOnWrongKey()
{
    const QByteArray key = QByteArray(32, 'k');
    const QByteArray wrong = QByteArray(32, 'x');
    QString error;
    const QByteArray enc = DataProtection::encrypt(QByteArray("secret"), key, QByteArray("aad"), &error);
    QVERIFY(!enc.isEmpty());

    QByteArray out;
    QVERIFY(!DataProtection::decrypt(enc, wrong, QByteArray("aad"), &out, &error));
    QVERIFY(!error.isEmpty());
}

void DataProtectionTest::decryptFailsOnTamperedData()
{
    const QByteArray key = QByteArray(32, 'k');
    QString error;
    QByteArray enc = DataProtection::encrypt(QByteArray("secret"), key, QByteArray("aad"), &error);
    QVERIFY(!enc.isEmpty());
    enc[enc.size() - 1] = static_cast<char>(enc.at(enc.size() - 1) ^ 0x01);

    QByteArray out;
    QVERIFY(!DataProtection::decrypt(enc, key, QByteArray("aad"), &out, &error));
}

void DataProtectionTest::decryptFailsOnCorruptHeaderUnsupportedVersionAndTruncated()
{
    const QByteArray key = QByteArray(32, 'k');
    QString error;
    const QByteArray enc = DataProtection::encrypt(QByteArray("secret"), key, QByteArray("aad"), &error);
    QVERIFY(!enc.isEmpty());

    QByteArray out;
    QByteArray badMagic = enc;
    badMagic[0] = 'X';
    QVERIFY(!DataProtection::decrypt(badMagic, key, QByteArray("aad"), &out, &error));

    QByteArray badVersion = enc;
    badVersion[6] = static_cast<char>(2); // version = 2 (little endian, low byte)
    badVersion[7] = 0;
    error.clear();
    QVERIFY(!DataProtection::decrypt(badVersion, key, QByteArray("aad"), &out, &error));
    QVERIFY(error.contains(QStringLiteral("неподдерживаемая версия")));

    QByteArray truncated = enc.left(enc.size() - 5);
    error.clear();
    QVERIFY(!DataProtection::decrypt(truncated, key, QByteArray("aad"), &out, &error));
}

void DataProtectionTest::legacyPlainCaseStoreIsReadableAndNotAutoMigrated()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));

    // Create legacy plaintext store (no key).
    const QByteArray emptyKey;
    CaseStore plainStore(path, &emptyKey);
    QString error;
    QVERIFY2(plainStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(plainStore.add(makeCase(QStringLiteral("CASE-001")), &error), qPrintable(error));

    QFile before(path);
    QVERIFY(before.open(QIODevice::ReadOnly));
    const QByteArray bytesBefore = before.readAll();
    before.close();
    QVERIFY(bytesBefore.startsWith("IBCS"));
    QVERIFY(!DataProtection::isEncryptedContainer(bytesBefore));

    // Read via store without key (legacy supported).
    CaseStore reader(path, &emptyKey);
    CaseRecord found;
    QVERIFY2(reader.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
    QCOMPARE(found.stages[0].options[0].explanation, QStringLiteral("Explanation 1-1"));

    QFile after(path);
    QVERIFY(after.open(QIODevice::ReadOnly));
    const QByteArray bytesAfter = after.readAll();
    after.close();
    QCOMPARE(bytesAfter, bytesBefore); // no auto-migration/rewrite on read
}

void DataProtectionTest::encryptedCaseStoreRoundTripAndNoPlainAnswersOnDisk()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray salt = QByteArray("0123456789abcdef");
    const QByteArray key = makeKey(QStringLiteral("password-123"), salt);
    QVERIFY(!key.isEmpty());

    CaseStore store(path, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001")), &error), qPrintable(error));

    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray disk = f.readAll();
    f.close();
    QVERIFY(DataProtection::isEncryptedContainer(disk));
    QVERIFY(!disk.contains("Explanation 1-1")); // answer/explanation not stored as plaintext
    QVERIFY(!disk.contains("Consequence 1-1"));
    QVERIFY(!disk.contains("Option 1-1"));

    CaseStore reader(path, &key);
    CaseRecord found;
    QVERIFY2(reader.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
    QCOMPARE(found.stages[0].options[0].explanation, QStringLiteral("Explanation 1-1"));

    // Wrong key should not decrypt.
    const QByteArray wrongKey(32, 'x');
    CaseStore wrong(path, &wrongKey);
    CaseRecord nope;
    QVERIFY(!wrong.findByKey(QStringLiteral("CASE-001"), &nope, &error));
}

void DataProtectionTest::linuxPermissionsForNewFiles()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString baseDir = dir.filePath(QStringLiteral("data"));
    QString error;
    QVERIFY2(ensurePrivateDirectory(baseDir, &error), qPrintable(error));
    QFileInfo dirInfo(baseDir);
    QVERIFY(dirInfo.exists());
    const QFile::Permissions dp = dirInfo.permissions();
    QVERIFY(dp.testFlag(QFileDevice::ReadOwner));
    QVERIFY(dp.testFlag(QFileDevice::WriteOwner));
    QVERIFY(dp.testFlag(QFileDevice::ExeOwner));
    QVERIFY(!dp.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!dp.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!dp.testFlag(QFileDevice::ExeGroup));
    QVERIFY(!dp.testFlag(QFileDevice::ReadOther));
    QVERIFY(!dp.testFlag(QFileDevice::WriteOther));
    QVERIFY(!dp.testFlag(QFileDevice::ExeOther));

    const QString path = QDir(baseDir).filePath(QStringLiteral("cases.bin"));
    const QByteArray key = makeKey(QStringLiteral("password-123"), QByteArray("0123456789abcdef"));
    CaseStore store(path, &key);
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const QFileInfo fileInfo(path);
    const QFile::Permissions fp = fileInfo.permissions();
    QVERIFY(fp.testFlag(QFileDevice::ReadOwner));
    QVERIFY(fp.testFlag(QFileDevice::WriteOwner));
    QVERIFY(!fp.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!fp.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!fp.testFlag(QFileDevice::ReadOther));
    QVERIFY(!fp.testFlag(QFileDevice::WriteOther));
#else
    QSKIP("POSIX permission check is Linux/Unix-specific");
#endif
}

void DataProtectionTest::realStorePathCreatesPrivateDirectoryForNewFile()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Real write path: CaseStore::initializeEmpty() -> writeStorePayload() creates missing parent dir.
    const QString nestedDir = dir.filePath(QStringLiteral("nested/data"));
    const QString filePath = QDir(nestedDir).filePath(QStringLiteral("cases.bin"));
    QVERIFY(!QFileInfo::exists(nestedDir));

    const QByteArray key(32, 'k');
    CaseStore store(filePath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const QFileInfo dirInfo(nestedDir);
    QVERIFY(dirInfo.exists());
    const QFile::Permissions dp = dirInfo.permissions();
    QVERIFY(dp.testFlag(QFileDevice::ReadOwner));
    QVERIFY(dp.testFlag(QFileDevice::WriteOwner));
    QVERIFY(dp.testFlag(QFileDevice::ExeOwner));
    QVERIFY(!dp.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!dp.testFlag(QFileDevice::WriteOther));

    const QFileInfo fileInfo(filePath);
    QVERIFY(fileInfo.exists());
    const QFile::Permissions fp = fileInfo.permissions();
    QVERIFY(fp.testFlag(QFileDevice::ReadOwner));
    QVERIFY(fp.testFlag(QFileDevice::WriteOwner));
    QVERIFY(!fp.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!fp.testFlag(QFileDevice::ReadOther));
#else
    QSKIP("POSIX permission check is Linux/Unix-specific");
#endif
}

void DataProtectionTest::existingDirectoryPermissionsAreNotChanged()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString existingDir = dir.filePath(QStringLiteral("existing"));
    QVERIFY(QDir().mkpath(existingDir));
    // Simulate an existing user directory with broader permissions.
    QVERIFY(QFile(existingDir).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                              QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                                              QFileDevice::ExeGroup));
    const auto before = QFileInfo(existingDir).permissions();

    const QString filePath = QDir(existingDir).filePath(QStringLiteral("cases.bin"));
    const QByteArray key(32, 'k');
    CaseStore store(filePath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const auto after = QFileInfo(existingDir).permissions();
    QCOMPARE(after, before); // not auto-changed
    QVERIFY(QFileInfo::exists(filePath));
#else
    QSKIP("POSIX permission check is Linux/Unix-specific");
#endif
}

void DataProtectionTest::permissionFailureAfterCommitReportsSavedButWarns()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString filePath = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray key(32, 'k');
    CaseStore store(filePath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001")), &error), qPrintable(error));

    // Existing committed file content before the operation.
    QFile beforeFile(filePath);
    QVERIFY(beforeFile.open(QIODevice::ReadOnly));
    const QByteArray before = beforeFile.readAll();
    beforeFile.close();
    QVERIFY(!before.isEmpty());

    // Simulate chmod failure AFTER commit (final file path, not temp marker).
    game::setPermissionApplyHookForTests([filePath](const QString &path, QFileDevice::Permissions, QString *hookError) {
        if (path == filePath) {
            if (hookError) {
                *hookError = QStringLiteral("simulated permission failure");
            }
            return false;
        }
        return true; // allow pre-commit temp-file permission step
    });

    error.clear();
    const bool ok = store.add(makeCase(QStringLiteral("CASE-002")), &error);
    game::resetPermissionApplyHookForTests();

    QVERIFY2(ok, qPrintable(error)); // data is already committed
    QVERIFY(error.contains(QStringLiteral("Данные сохранены")));
    QVERIFY(error.contains(QStringLiteral("simulated permission failure")));

    // File was actually replaced (contains the new record) despite permission warning.
    QFile afterFile(filePath);
    QVERIFY(afterFile.open(QIODevice::ReadOnly));
    const QByteArray after = afterFile.readAll();
    afterFile.close();
    QVERIFY(after != before);
    QVERIFY(DataProtection::isEncryptedContainer(after));

    const QByteArray verifyKey(32, 'k');
    CaseStore verifyStore(filePath, &verifyKey);
    QString verifyError;
    CaseRecord found;
    QVERIFY2(verifyStore.findByKey(QStringLiteral("CASE-002"), &found, &verifyError), qPrintable(verifyError));
#else
    QSKIP("POSIX permission check is Linux/Unix-specific");
#endif
}

void DataProtectionTest::permissionFailureBeforeWriteLeavesExistingFileUnchanged()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString filePath = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray key(32, 'k');
    CaseStore store(filePath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001")), &error), qPrintable(error));

    QFile beforeFile(filePath);
    QVERIFY(beforeFile.open(QIODevice::ReadOnly));
    const QByteArray before = beforeFile.readAll();
    beforeFile.close();

    bool sawTempPermissionStep = false;
    // Fail on pre-commit temp-file permission step (before writing sensitive payload).
    game::setPermissionApplyHookForTests([&](const QString &path, QFileDevice::Permissions, QString *hookError) {
        if (path.endsWith(QStringLiteral(".qsave.tmp"))) {
            sawTempPermissionStep = true;
            if (hookError) {
                *hookError = QStringLiteral("simulated temp permission failure");
            }
            return false;
        }
        return true;
    });

    error.clear();
    const bool ok = store.add(makeCase(QStringLiteral("CASE-002")), &error);
    game::resetPermissionApplyHookForTests();

    QVERIFY(!ok);
    QVERIFY(sawTempPermissionStep);
    QVERIFY(error.contains(QStringLiteral("simulated temp permission failure")));
    QVERIFY(!error.contains(QStringLiteral("Данные сохранены")));

    // Original file must remain unchanged (commit was not performed).
    QFile afterFile(filePath);
    QVERIFY(afterFile.open(QIODevice::ReadOnly));
    const QByteArray after = afterFile.readAll();
    afterFile.close();
    QCOMPARE(after, before);

    const QByteArray verifyKey(32, 'k');
    CaseStore verifyStore(filePath, &verifyKey);
    QString verifyError;
    CaseRecord found;
    QVERIFY(!verifyStore.findByKey(QStringLiteral("CASE-002"), &found, &verifyError));
#else
    QSKIP("POSIX permission check is Linux/Unix-specific");
#endif
}

void DataProtectionTest::sensitiveBytesClearsOwnedBufferWithoutTouchingOtherCopy()
{
    QByteArray original("secret-key-material-1234567890");
    const QByteArray copyBefore = original; // independent value used for comparison only

    game::SensitiveBytes sensitive(original);
    QCOMPARE(sensitive.bytes(), original);

    sensitive.clear();
    QVERIFY(sensitive.isEmpty());
    QVERIFY(sensitive.bytes().isEmpty());

    // The separate original object was not passed as owned buffer and remains unchanged.
    QCOMPARE(original, copyBefore);
}

void DataProtectionTest::authFlowClearsKeyOnWrongPasswordAndCancel()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString credsPath = dir.filePath(QStringLiteral("credentials.bin"));

    game::AuthFlow setupFlow(credsPath);
    QString error;
    QVERIFY2(setupFlow.start(&error), qPrintable(error));
    QCOMPARE(setupFlow.stage(), game::AuthStage::Setup);

    QString message;
    QVERIFY2(setupFlow.submit(QStringLiteral("password-123"), QStringLiteral("password-123"), &message, &error),
             qPrintable(error + QStringLiteral(" / ") + message));
    QCOMPARE(setupFlow.stage(), game::AuthStage::Ready);
    QVERIFY(!setupFlow.dataKey().isEmpty());

    game::SensitiveBytes moved = setupFlow.takeDataKey();
    QVERIFY(!moved.isEmpty());
    QVERIFY(setupFlow.dataKey().isEmpty()); // moved out

    // Wrong password: must not produce a ready key.
    game::AuthFlow loginFlow(credsPath);
    QVERIFY2(loginFlow.start(&error), qPrintable(error));
    QCOMPARE(loginFlow.stage(), game::AuthStage::Login);

    error.clear();
    message.clear();
    QVERIFY(!loginFlow.submit(QStringLiteral("wrong-password"), QString(), &message, &error));
    QCOMPARE(loginFlow.stage(), game::AuthStage::Login);
    QVERIFY(loginFlow.dataKey().isEmpty());
    QVERIFY(message.contains(QStringLiteral("Неверный пароль")));
    QVERIFY(!message.contains(QStringLiteral("password-123")));
    QVERIFY(!message.contains(QStringLiteral("wrong-password")));

    // Cancel also clears.
    QVERIFY(loginFlow.submit(QStringLiteral("password-123"), QString(), &message, &error));
    QCOMPARE(loginFlow.stage(), game::AuthStage::Ready);
    QVERIFY(!loginFlow.dataKey().isEmpty());
    loginFlow.cancel();
    QCOMPARE(loginFlow.stage(), game::AuthStage::Cancelled);
    QVERIFY(loginFlow.dataKey().isEmpty());
}


void DataProtectionTest::decryptFromFileRejectsOversizedFileBeforeRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("big.bin"));

    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    const QByteArray chunk(1024 * 1024, 'Z');
    // Exceed kMaxProtectedFileBytes (32 MiB) with a bit of margin.
    for (int i = 0; i < 33; ++i) {
        QCOMPARE(f.write(chunk), chunk.size());
    }
    f.close();
    QVERIFY(QFileInfo(path).size() > DataProtection::kMaxProtectedFileBytes);

    QByteArray out;
    QString error;
    QVERIFY(!DataProtection::decryptFromFile(path, QByteArray(32, 'k'), QByteArray("aad"), &out, &error));
    QVERIFY(error.contains(QStringLiteral("превышает допустимый размер")));
    QVERIFY(out.isEmpty());
}
QTEST_MAIN(DataProtectionTest)
#include "dataprotection_tests.moc"
