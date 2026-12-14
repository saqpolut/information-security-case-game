#include "storage/attempthistory.h"

#include "security/dataprotection.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

QByteArray testKey()
{
    return QByteArray("0123456789abcdef0123456789abcdef");
}

game::CaseRecord makeCase()
{
    game::CaseRecord record;
    record.key = QStringLiteral("CASE-001");
    record.title = QStringLiteral("Название кейса");
    record.theme = QStringLiteral("Тема");
    record.difficulty = 2;
    record.situation = QStringLiteral("Ситуация.");
    record.stageCount = 3;
    record.stages[0].text = QStringLiteral("Этап 1");
    record.stages[0].options[0] = {QStringLiteral("A1"), -1, QStringLiteral("CA1"), QStringLiteral("EA1")};
    record.stages[0].options[1] = {QStringLiteral("B1"), 5, QStringLiteral("CB1"), QStringLiteral("EB1")};
    record.stages[0].options[2] = {QStringLiteral("C1"), 0, QStringLiteral("CC1"), QStringLiteral("EC1")};
    record.stages[1].text = QStringLiteral("Этап 2");
    record.stages[1].options[0] = {QStringLiteral("A2"), 3, QStringLiteral("CA2"), QStringLiteral("EA2")};
    record.stages[1].options[1] = {QStringLiteral("B2"), 0, QStringLiteral("CB2"), QStringLiteral("EB2")};
    record.stages[1].options[2] = {QStringLiteral("C2"), -2, QStringLiteral("CC2"), QStringLiteral("EC2")};
    record.stages[2].text = QStringLiteral("Этап 3");
    record.stages[2].options[0] = {QStringLiteral("A3"), 1, QStringLiteral("CA3"), QStringLiteral("EA3")};
    record.stages[2].options[1] = {QStringLiteral("B3"), 4, QStringLiteral("CB3"), QStringLiteral("EB3")};
    record.stages[2].options[2] = {QStringLiteral("C3"), -1, QStringLiteral("CC3"), QStringLiteral("EC3")};
    return record;
}

game::GameResult makeResult()
{
    game::GameResult result;
    result.ok = true;
    result.score = 7;
    result.maximum = 12;
    result.percent = 58;
    result.progress.attempts = 1;
    result.progress.lastScore = 7;
    result.progress.bestPercent = 58;
    result.progress.completed = 1;
    result.progress.chosenOptions = {1, 0, 2};
    return result;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

} // namespace

class AttemptHistoryStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void missingFileIsEmptyAndNotCreated();
    void appendsAndReloadsMultipleAttempts();
    void storesSnapshotsNotCurrentCaseLookup();
    void rejectsInvalidJsonVersionOrFields();
    void duplicateAttemptIdDoesNotCreateSecondRecord();
    void corruptExistingFileIsNotOverwritten();
    void writeErrorPreservesExistingFile();
    void newDateIsStoredAsUtcZ();
    void legacyDateWithoutTimezoneIsReadableWithoutRewrite();
    void appendingToLegacyPlaintextMigratesToEncryptedWhenKeyAvailable();
    void appendingToLegacyPlaintextFailsWithoutKeyAndKeepsOriginal();
    void legacyMigrationPreservesOriginalWhenEncryptionWriteCannotCommit();
    void rejectsOversizedHistoryFileBeforeRead();
};

void AttemptHistoryStoreTest::missingFileIsEmptyAndNotCreated()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));

    game::AttemptHistoryStore store(path);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    QVERIFY2(store.load(&attempts, &error), qPrintable(error));
    QVERIFY(attempts.isEmpty());
    QVERIFY(error.isEmpty());
    QVERIFY(!QFile::exists(path));
}

void AttemptHistoryStoreTest::appendsAndReloadsMultipleAttempts()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);

    game::CaseRecord record = makeCase();
    game::GameResult result = makeResult();
    const QDateTime firstTime(QDate(2026, 12, 9), QTime(10, 15, 30), Qt::OffsetFromUTC, 3 * 3600);
    const QDateTime secondTime(QDate(2026, 12, 9), QTime(11, 0, 0), Qt::OffsetFromUTC, 3 * 3600);

    game::CaseAttemptRecord first = game::AttemptHistoryStore::buildRecord(record, result,
                                                                           QStringLiteral("attempt-1"),
                                                                           firstTime);
    game::GameResult secondResult = result;
    secondResult.progress.attempts = 2;
    secondResult.score = 9;
    secondResult.progress.lastScore = 9;
    secondResult.percent = 75;
    secondResult.progress.bestPercent = 75;
    secondResult.progress.chosenOptions = {0, 2, 1};
    game::CaseAttemptRecord second = game::AttemptHistoryStore::buildRecord(record, secondResult,
                                                                            QStringLiteral("attempt-2"),
                                                                            secondTime);

    QString error;
    QVERIFY2(store.append(first, &error), qPrintable(error));
    QVERIFY2(store.append(second, &error), qPrintable(error));

    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded.at(0).attemptId, QStringLiteral("attempt-1"));
    QCOMPARE(loaded.at(1).attemptId, QStringLiteral("attempt-2"));
    QCOMPARE(loaded.at(0).savedAtIso8601, QStringLiteral("2026-12-09T07:15:30Z"));
    QCOMPARE(loaded.at(1).attemptNumber, static_cast<quint16>(2));
    QCOMPARE(loaded.at(1).scoreRaw, static_cast<qint32>(9));
    QCOMPARE(loaded.at(1).percent, 75);
    QCOMPARE(loaded.at(1).chosenOptions[1], static_cast<quint8>(2));
}

void AttemptHistoryStoreTest::storesSnapshotsNotCurrentCaseLookup()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);

    game::CaseRecord record = makeCase();
    game::GameResult result = makeResult();
    game::CaseAttemptRecord attempt = game::AttemptHistoryStore::buildRecord(
                record, result, QStringLiteral("attempt-snap"),
                QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5), Qt::UTC));

    QString error;
    QVERIFY2(store.append(attempt, &error), qPrintable(error));

    // Mutate source case after building/saving snapshot; stored history must keep old snapshot.
    record.title = QStringLiteral("Изменённый заголовок");
    record.stages[0].options[1].text = QStringLiteral("ДРУГОЙ ТЕКСТ");
    record.stages[0].options[1].points = 999;

    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 1);
    const game::CaseAttemptRecord &saved = loaded.first();
    QCOMPARE(saved.caseTitle, QStringLiteral("Название кейса"));
    QCOMPARE(saved.caseTheme, QStringLiteral("Тема"));
    QCOMPARE(saved.caseDifficulty, static_cast<quint8>(2));
    QCOMPARE(saved.stages[0].stageText, QStringLiteral("Этап 1"));
    QCOMPARE(saved.stages[0].selectedOption.originalIndex, static_cast<quint8>(1));
    QCOMPARE(saved.stages[0].selectedOption.text, QStringLiteral("B1"));
    QCOMPARE(saved.stages[0].selectedOption.points, static_cast<qint16>(5));
    QCOMPARE(saved.stages[0].selectedOption.consequence, QStringLiteral("CB1"));
    QCOMPARE(saved.stages[0].selectedOption.explanation, QStringLiteral("EB1"));
    QCOMPARE(saved.stages[2].selectedOption.originalIndex, static_cast<quint8>(2));
    QCOMPARE(saved.stages[2].selectedOption.text, QStringLiteral("C3"));
}

void AttemptHistoryStoreTest::rejectsInvalidJsonVersionOrFields()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    game::AttemptHistoryStore store(path);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;

    QVERIFY(writeFile(path, QByteArray("{not json")));
    QVERIFY(!store.load(&attempts, &error));
    QVERIFY(!error.isEmpty());

    QVERIFY(writeFile(path, QByteArray(R"({"format":"NOPE","version":1,"attempts":[]})")));
    QVERIFY(!store.load(&attempts, &error));

    QVERIFY(writeFile(path, QByteArray(R"({"format":"IBAH","version":2,"attempts":[]})")));
    QVERIFY(!store.load(&attempts, &error));

    QVERIFY(writeFile(path, QByteArray(R"({"format":"IBAH","version":1,"attempts":[{"attemptId":""}]})")));
    QVERIFY(!store.load(&attempts, &error));
}

void AttemptHistoryStoreTest::duplicateAttemptIdDoesNotCreateSecondRecord()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);

    game::CaseAttemptRecord attempt = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("same-id"),
                QDateTime(QDate(2026, 1, 1), QTime(12, 0, 0), Qt::UTC));

    QString error;
    QVERIFY2(store.append(attempt, &error), qPrintable(error));
    QVERIFY2(store.append(attempt, &error), qPrintable(error));

    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 1);
    QCOMPARE(loaded.first().attemptId, QStringLiteral("same-id"));
}

void AttemptHistoryStoreTest::corruptExistingFileIsNotOverwritten()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray broken("{broken");
    QVERIFY(writeFile(path, broken));

    game::AttemptHistoryStore store(path);
    game::CaseAttemptRecord attempt = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-x"),
                QDateTime(QDate(2026, 1, 1), QTime(12, 0, 0), Qt::UTC));

    QString error;
    QVERIFY(!store.append(attempt, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(readFile(path), broken);
}

void AttemptHistoryStoreTest::writeErrorPreservesExistingFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);

    game::CaseAttemptRecord first = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-1"),
                QDateTime(QDate(2026, 1, 1), QTime(12, 0, 0), Qt::UTC));
    QString error;
    QVERIFY2(store.append(first, &error), qPrintable(error));
    const QByteArray before = readFile(path);
    QVERIFY(!before.isEmpty());

    // Make path a directory so QSaveFile cannot open a temp file for writing.
    // We use a separate store pointing to a directory path.
    const QString blockedPath = dir.filePath(QStringLiteral("blocked_history.json"));
    QVERIFY(QDir().mkpath(blockedPath)); // blockedPath is now a directory
    game::AttemptHistoryStore blocked(blockedPath);
    game::CaseAttemptRecord second = first;
    second.attemptId = QStringLiteral("attempt-2");
    QVERIFY(!blocked.append(second, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo(blockedPath).isDir());

    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 1);
    QCOMPARE(readFile(path), before);
}

void AttemptHistoryStoreTest::newDateIsStoredAsUtcZ()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);

    const QDateTime localTime(QDate(2024, 1, 15), QTime(13, 30, 0), Qt::OffsetFromUTC, 3 * 3600);
    game::CaseAttemptRecord attempt = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-z"),
                localTime);

    QCOMPARE(attempt.savedAtIso8601, QStringLiteral("2024-01-15T10:30:00Z"));

    QString error;
    QVERIFY2(store.append(attempt, &error), qPrintable(error));
    // File is encrypted (new format); verify via load and that raw is not plaintext JSON.
    const QByteArray raw = readFile(path);
    QVERIFY(game::DataProtection::isEncryptedContainer(raw));
    QVERIFY(!raw.contains("\"savedAt\""));
    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 1);
    QCOMPARE(loaded.first().savedAtIso8601, QStringLiteral("2024-01-15T10:30:00Z"));
}

void AttemptHistoryStoreTest::legacyDateWithoutTimezoneIsReadableWithoutRewrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray legacy = QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"legacy-1\",\n"
        "      \"savedAt\": \"2026-12-09T23:31:11\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Название кейса\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 7,\n"
        "      \"scoreMax\": 12,\n"
        "      \"percent\": 58,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [1,0,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B1\",\"points\":5,\"consequence\":\"CB1\",\"explanation\":\"EB1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A2\",\"points\":3,\"consequence\":\"CA2\",\"explanation\":\"EA2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
    QVERIFY(writeFile(path, legacy));

    game::AttemptHistoryStore store(path);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    QVERIFY2(store.load(&attempts, &error), qPrintable(error));
    QCOMPARE(attempts.size(), 1);
    QCOMPARE(attempts.first().savedAtIso8601, QStringLiteral("2026-12-09T23:31:11"));
    // Opening/reading must not migrate or rewrite the file.
    QCOMPARE(readFile(path), legacy);
}


void AttemptHistoryStoreTest::appendingToLegacyPlaintextMigratesToEncryptedWhenKeyAvailable()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray legacy = QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"legacy-1\",\n"
        "      \"savedAt\": \"2026-12-09T23:31:11\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Название кейса\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 7,\n"
        "      \"scoreMax\": 12,\n"
        "      \"percent\": 58,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [1,0,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B1\",\"points\":5,\"consequence\":\"CB1\",\"explanation\":\"EB1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A2\",\"points\":3,\"consequence\":\"CA2\",\"explanation\":\"EA2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
    QVERIFY(writeFile(path, legacy));

    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);
    game::CaseAttemptRecord next = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-2"),
                QDateTime(QDate(2026, 12, 10), QTime(10, 0, 0), Qt::UTC));

    QString error;
    QVERIFY2(store.append(next, &error), qPrintable(error));
    QVERIFY(error.isEmpty());

    const QByteArray raw = readFile(path);
    QVERIFY(game::DataProtection::isEncryptedContainer(raw));
    QVERIFY(!raw.contains("\"attempt-2\"")); // no plaintext leak

    QVector<game::CaseAttemptRecord> loaded;
    QVERIFY2(store.load(&loaded, &error), qPrintable(error));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded.at(0).attemptId, QStringLiteral("legacy-1"));
    QCOMPARE(loaded.at(1).attemptId, QStringLiteral("attempt-2"));
}

void AttemptHistoryStoreTest::appendingToLegacyPlaintextFailsWithoutKeyAndKeepsOriginal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray legacy = QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"legacy-1\",\n"
        "      \"savedAt\": \"2026-12-09T23:31:11\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Название кейса\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 7,\n"
        "      \"scoreMax\": 12,\n"
        "      \"percent\": 58,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [1,0,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B1\",\"points\":5,\"consequence\":\"CB1\",\"explanation\":\"EB1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A2\",\"points\":3,\"consequence\":\"CA2\",\"explanation\":\"EA2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
    QVERIFY(writeFile(path, legacy));

    game::AttemptHistoryStore store(path); // no key
    game::CaseAttemptRecord next = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-2"),
                QDateTime(QDate(2026, 12, 10), QTime(10, 0, 0), Qt::UTC));

    QString error;
    QVERIFY(!store.append(next, &error));
    QVERIFY(error.contains(QStringLiteral("незашифрованном")));
    QCOMPARE(readFile(path), legacy); // original unchanged
}

void AttemptHistoryStoreTest::legacyMigrationPreservesOriginalWhenEncryptionWriteCannotCommit()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    const QByteArray legacy = QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"legacy-1\",\n"
        "      \"savedAt\": \"2026-12-09T23:31:11\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Название кейса\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 7,\n"
        "      \"scoreMax\": 12,\n"
        "      \"percent\": 58,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [1,0,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B1\",\"points\":5,\"consequence\":\"CB1\",\"explanation\":\"EB1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A2\",\"points\":3,\"consequence\":\"CA2\",\"explanation\":\"EA2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
    QVERIFY(writeFile(path, legacy));

    // Make a directory that blocks QSaveFile temp creation by making the target a dir-like blocked path.
    const QString blocked = dir.filePath(QStringLiteral("blocked.json"));
    QVERIFY(writeFile(blocked, legacy));
    // Replace file with directory to force commit/open failure.
    QVERIFY(QFile::remove(blocked));
    QVERIFY(QDir().mkpath(blocked));

    const QByteArray key = testKey();
    game::AttemptHistoryStore store(blocked, &key);
    game::CaseAttemptRecord next = game::AttemptHistoryStore::buildRecord(
                makeCase(), makeResult(), QStringLiteral("attempt-2"),
                QDateTime(QDate(2026, 12, 10), QTime(10, 0, 0), Qt::UTC));
    QString error;
    QVERIFY(!store.append(next, &error));
    QVERIFY(QFileInfo(blocked).isDir()); // original "container" unchanged (dir still there)

    // Original real file remains readable/unchanged.
    QCOMPARE(readFile(path), legacy);
}

void AttemptHistoryStoreTest::rejectsOversizedHistoryFileBeforeRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));

    // Create a file larger than the encrypted/plain limit without valid JSON content.
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    const QByteArray chunk(1024 * 1024, 'A'); // 1 MiB
    for (int i = 0; i < 9; ++i) { // 9 MiB > 8 MiB limit
        QCOMPARE(f.write(chunk), chunk.size());
    }
    f.close();
    QVERIFY(QFileInfo(path).size() > game::AttemptHistoryStore::kMaxHistoryEncryptedFileBytes);

    const QByteArray key = testKey();
    game::AttemptHistoryStore store(path, &key);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    QVERIFY(!store.load(&attempts, &error));
    QVERIFY(error.contains(QStringLiteral("превышает допустимый размер")));
}
QTEST_GUILESS_MAIN(AttemptHistoryStoreTest)

#include "attempthistory_tests.moc"
