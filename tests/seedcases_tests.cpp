#include "tools/seedcases.h"

#include "auth/credentials.h"
#include "io/binarycodec.h"
#include "security/dataprotection.h"
#include "storage/casestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class SeedCasesTest : public QObject
{
    Q_OBJECT

private slots:
    void loadsAllPreparedCases();
    void refusesExistingCases();
    void rejectsMissingDirectory();
    void syncCreatesEncryptedBaseOnCleanStart();
    void syncIsIdempotentAndKeepsUserData();
    void syncAddsMissingCasesWithoutOverwritingExisting();
    void deletedStandardCaseIsNotRestored();
    void deletedStandardCaseDoesNotBlockOtherMissingImports();
};

namespace {

QByteArray readFileBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

QStringList expectedKeys()
{
    return {
        QStringLiteral("CASE-001"),
        QStringLiteral("CASE-002"),
        QStringLiteral("CASE-003"),
        QStringLiteral("CASE-004"),
        QStringLiteral("CASE-005"),
    };
}

bool createCredentials(const QString &directoryPath, QByteArray *before, QString *error)
{
    const QString path = QDir(directoryPath).filePath(QStringLiteral("credentials.bin"));
    game::Credentials credentials(path);
    if (!credentials.setup(QStringLiteral("seed-test-password"),
                           QStringLiteral("seed-test-password"), error)) {
        return false;
    }
    *before = readFileBytes(path);
    return !before->isEmpty();
}

} // namespace

void SeedCasesTest::loadsAllPreparedCases()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QByteArray credentialsBefore;
    QString error;
    QVERIFY2(createCredentials(directory.path(), &credentialsBefore, &error),
             qPrintable(error));

    game::tools::SeedCasesResult result;
    QVERIFY2(game::tools::seedCases(directory.path(),
                                    QStringLiteral(GAME_CASES_SOURCE), &result),
             qPrintable(result.message));
    QVERIFY(result.ok);
    QCOMPARE(result.loadedKeys, expectedKeys());
    QVERIFY(result.credentialsFound);

    const QString credentialsPath = directory.filePath(QStringLiteral("credentials.bin"));
    const QByteArray credentialsAfter = readFileBytes(credentialsPath);
    QCOMPARE(credentialsAfter, credentialsBefore);
    game::Credentials credentials(credentialsPath);
    QVERIFY2(credentials.validateFile(&error), qPrintable(error));
    bool matches = false;
    QVERIFY2(credentials.verifyPassword(QStringLiteral("seed-test-password"), &matches, &error),
             qPrintable(error));
    QVERIFY(matches);

    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    QVERIFY(QFileInfo::exists(casesPath));
    QCOMPARE(QFileInfo(casesPath).size(),
             qint64(game::BinaryLayout::headerSize + 5 * game::BinaryLayout::recordSize));
    QCOMPARE(readFileBytes(casesPath).left(game::BinaryLayout::signatureSize),
             QByteArray("IBCS"));

    game::CaseStore store(casesPath);
    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(5));

    for (const QString &key : expectedKeys()) {
        game::CaseRecord record;
        QVERIFY2(store.findByKey(key, &record, &error), qPrintable(error));
        QCOMPARE(record.key, key);
        QVERIFY(!record.title.isEmpty());
        QCOMPARE(record.stageCount, quint8(3));
    }

    // CASE-003: situation must not give away the answer; correct action remains in options/feedback.
    {
        game::CaseRecord case3;
        QVERIFY2(store.findByKey(QStringLiteral("CASE-003"), &case3, &error), qPrintable(error));
        QCOMPARE(case3.theme, QStringLiteral("устройства"));
        QCOMPARE(case3.difficulty, quint8(2));
        QVERIFY(!case3.situation.contains(QStringLiteral("Передайте его"), Qt::CaseInsensitive));
        QVERIFY(!case3.situation.contains(QStringLiteral("не подключая"), Qt::CaseInsensitive));
        QVERIFY(case3.situation.contains(QStringLiteral("неизвестны"), Qt::CaseInsensitive));
        bool hasCorrectAction = false;
        bool hasExplanation = false;
        for (const game::Stage &stage : case3.stages) {
            for (const game::Option &opt : stage.options) {
                if (opt.text.contains(QStringLiteral("Не включать устройство и передать его в IT"), Qt::CaseInsensitive)) {
                    hasCorrectAction = true;
                    QVERIFY(!opt.explanation.isEmpty());
                    hasExplanation = true;
                }
            }
        }
        QVERIFY2(hasCorrectAction, "CASE-003 must keep the correct action in options");
        QVERIFY2(hasExplanation, "CASE-003 must keep explanation for correct action");
    }

    const QStringList files = QDir(directory.path()).entryList(QDir::Files, QDir::Name);
    QCOMPARE(files, (QStringList{QStringLiteral("cases.bin"), QStringLiteral("credentials.bin")}));
}

void SeedCasesTest::refusesExistingCases()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QByteArray credentialsBefore;
    QString error;
    QVERIFY2(createCredentials(directory.path(), &credentialsBefore, &error),
             qPrintable(error));

    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(casesPath);
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const QByteArray casesBefore = readFileBytes(casesPath);
    QVERIFY(!casesBefore.isEmpty());

    game::tools::SeedCasesResult result;
    QVERIFY(!game::tools::seedCases(directory.path(),
                                    QStringLiteral(GAME_CASES_SOURCE), &result));
    QVERIFY(!result.ok);
    QVERIFY2(result.message.contains(QStringLiteral("уже существует")),
             qPrintable(result.message));
    QCOMPARE(readFileBytes(casesPath), casesBefore);
    QCOMPARE(readFileBytes(directory.filePath(QStringLiteral("credentials.bin"))),
             credentialsBefore);

    quint32 count = 1;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(0));
}

void SeedCasesTest::rejectsMissingDirectory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString missing = directory.filePath(QStringLiteral("missing"));

    game::tools::SeedCasesResult result;
    QVERIFY(!game::tools::seedCases(missing, QStringLiteral(GAME_CASES_SOURCE), &result));
    QVERIFY(!result.ok);
    QVERIFY2(result.message.contains(QStringLiteral("не существует")),
             qPrintable(result.message));
    QVERIFY(!QFileInfo::exists(QDir(missing).filePath(QStringLiteral("cases.bin"))));
}

namespace {

game::CaseRecord makeCustomCase(const QString &key, const QString &title)
{
    game::CaseRecord record;
    record.key = key;
    record.title = title;
    record.theme = QStringLiteral("пользоват.");
    record.difficulty = 1;
    record.situation = QStringLiteral("Пользовательская ситуация.");
    record.stageCount = 3;
    for (int stage = 0; stage < 3; ++stage) {
        record.stages[stage].text = QStringLiteral("Этап %1").arg(stage + 1);
        for (int option = 0; option < 3; ++option) {
            record.stages[stage].options[option].text = QStringLiteral("Вариант %1").arg(option + 1);
            record.stages[stage].options[option].points = option == 1 ? 2 : (option == 0 ? 0 : -1);
            record.stages[stage].options[option].consequence = QStringLiteral("Последствие");
            record.stages[stage].options[option].explanation = QStringLiteral("Пояснение");
        }
    }
    return record;
}

} // namespace

void SeedCasesTest::syncCreatesEncryptedBaseOnCleanStart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::tools::SeedCasesResult result;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &result),
             qPrintable(result.message));
    QVERIFY(result.ok);
    QVERIFY(result.created);
    QCOMPARE(result.addedCount, 5);
    QCOMPARE(result.loadedKeys, expectedKeys());

    const QByteArray bytes = readFileBytes(casesPath);
    QVERIFY(bytes.startsWith("IBENC1"));
    QVERIFY(!bytes.contains("CASE-001"));

    game::CaseStore store(casesPath, &key);
    quint32 count = 0;
    QString error;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(5));
    for (const QString &caseKey : expectedKeys()) {
        game::CaseRecord record;
        QVERIFY2(store.findByKey(caseKey, &record, &error), qPrintable(error));
        QCOMPARE(record.key, caseKey);
    }
    // No temp CASE-006..008 imported.
    game::CaseRecord extra;
    QVERIFY(!store.findByKey(QStringLiteral("CASE-006"), &extra, &error));
}

void SeedCasesTest::syncIsIdempotentAndKeepsUserData()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::tools::SeedCasesResult first;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &first),
             qPrintable(first.message));

    game::CaseStore store(casesPath, &key);
    QString error;
    game::CaseRecord record;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &record, &error), qPrintable(error));
    record.progress.attempts = 2;
    record.progress.lastScore = 10;
    record.progress.bestPercent = 55;
    record.progress.completed = 1;
    record.progress.chosenOptions = {1, 0, 2};
    QVERIFY2(store.updateProgress(QStringLiteral("CASE-001"), record.progress, &error), qPrintable(error));

    const QByteArray before = readFileBytes(casesPath);
    game::tools::SeedCasesResult second;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &second),
             qPrintable(second.message));
    QVERIFY(second.ok);
    QVERIFY(!second.created);
    QCOMPARE(second.addedCount, 0);
    QCOMPARE(readFileBytes(casesPath), before);

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(5));
    game::CaseRecord after;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &after, &error), qPrintable(error));
    QCOMPARE(after.progress.attempts, quint16(2));
    QCOMPARE(after.progress.bestPercent, quint8(55));
    QCOMPARE(after.progress.chosenOptions[2], quint8(2));
}

void SeedCasesTest::syncAddsMissingCasesWithoutOverwritingExisting()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::CaseStore store(casesPath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    game::CaseRecord custom = makeCustomCase(QStringLiteral("CASE-002"), QStringLiteral("Мой кейс"));
    custom.progress.attempts = 1;
    custom.progress.lastScore = 7;
    custom.progress.bestPercent = 42;
    custom.progress.completed = 1;
    custom.progress.chosenOptions = {0, 1, 2};
    QVERIFY2(store.add(custom, &error), qPrintable(error));
    QVERIFY2(store.add(makeCustomCase(QStringLiteral("CASE-010"), QStringLiteral("Пользовательский")), &error), qPrintable(error));

    const QByteArray beforeCase2 = [&]() {
        game::CaseRecord r;
        store.findByKey(QStringLiteral("CASE-002"), &r, &error);
        QString e;
        return game::encodeRecord(r, &e);
    }();

    game::tools::SeedCasesResult result;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &result),
             qPrintable(result.message));
    QVERIFY(result.ok);
    QVERIFY(!result.created);
    QCOMPARE(result.addedCount, 4); // CASE-001,003,004,005

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(6)); // CASE-002 + CASE-010 + 4 missing standard

    game::CaseRecord kept;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-002"), &kept, &error), qPrintable(error));
    QCOMPARE(kept.title, QStringLiteral("Мой кейс"));
    QCOMPARE(kept.progress.bestPercent, quint8(42));
    QCOMPARE(kept.progress.attempts, quint16(1));
    QString e2;
    QCOMPARE(game::encodeRecord(kept, &e2), beforeCase2);

    game::CaseRecord userCase;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-010"), &userCase, &error), qPrintable(error));
    QCOMPARE(userCase.title, QStringLiteral("Пользовательский"));

    for (const QString &caseKey : QStringList{QStringLiteral("CASE-001"), QStringLiteral("CASE-003"),
                                              QStringLiteral("CASE-004"), QStringLiteral("CASE-005")}) {
        game::CaseRecord r;
        QVERIFY2(store.findByKey(caseKey, &r, &error), qPrintable(error));
    }
}

void SeedCasesTest::deletedStandardCaseIsNotRestored()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::tools::SeedCasesResult first;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &first),
             qPrintable(first.message));

    game::CaseStore store(casesPath, &key);
    QString error;
    // Mark standard case as deleted by user (tombstone) and remove it from base.
    QVERIFY2(game::tools::markBuiltInCaseDeleted(casesPath, QStringLiteral("CASE-002"), &key, &error), qPrintable(error));
    QVERIFY2(store.remove(QStringLiteral("CASE-002"), &error), qPrintable(error));

    game::tools::SeedCasesResult second;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &second),
             qPrintable(second.message));
    QVERIFY(second.ok);
    QCOMPARE(second.addedCount, 0);

    game::CaseRecord missing;
    QVERIFY(!store.findByKey(QStringLiteral("CASE-002"), &missing, &error));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(4));
}

void SeedCasesTest::deletedStandardCaseDoesNotBlockOtherMissingImports()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString casesPath = directory.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::CaseStore store(casesPath, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    // Existing standard case with user progress must be preserved.
    game::CaseRecord case1 = makeCustomCase(QStringLiteral("CASE-001"), QStringLiteral("Мой кейс 1"));
    case1.progress.attempts = 3;
    case1.progress.bestPercent = 77;
    case1.progress.completed = 1;
    case1.progress.chosenOptions = {2, 1, 0};
    QVERIFY2(store.add(case1, &error), qPrintable(error));

    // User custom case must be preserved.
    QVERIFY2(store.add(makeCustomCase(QStringLiteral("CASE-010"), QStringLiteral("Пользовательский")), &error), qPrintable(error));

    // CASE-002 was deleted by user earlier -> tombstone exists, record absent.
    QVERIFY2(game::tools::markBuiltInCaseDeleted(casesPath, QStringLiteral("CASE-002"), &key, &error), qPrintable(error));

    game::tools::SeedCasesResult result;
    QVERIFY2(game::tools::syncBuiltInCases(casesPath, QStringLiteral(GAME_CASES_SOURCE), &key, &result),
             qPrintable(result.message));
    QVERIFY(result.ok);
    // CASE-003,004,005 should be imported; CASE-002 must not; CASE-001 exists.
    QCOMPARE(result.addedCount, 3);

    game::CaseRecord kept;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &kept, &error), qPrintable(error));
    QCOMPARE(kept.title, QStringLiteral("Мой кейс 1"));
    QCOMPARE(kept.progress.attempts, quint16(3));
    QCOMPARE(kept.progress.bestPercent, quint8(77));

    game::CaseRecord userCase;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-010"), &userCase, &error), qPrintable(error));
    QCOMPARE(userCase.title, QStringLiteral("Пользовательский"));

    game::CaseRecord deleted;
    QVERIFY(!store.findByKey(QStringLiteral("CASE-002"), &deleted, &error));

    for (const QString &caseKey : QStringList{QStringLiteral("CASE-003"), QStringLiteral("CASE-004"), QStringLiteral("CASE-005")}) {
        game::CaseRecord r;
        QVERIFY2(store.findByKey(caseKey, &r, &error), qPrintable(error));
    }
}

QTEST_GUILESS_MAIN(SeedCasesTest)

#include "seedcases_tests.moc"
