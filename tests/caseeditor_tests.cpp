#include "ui/caseeditor.h"

#include "core/validation.h"
#include "io/binarycodec.h"
#include "storage/attempthistory.h"
#include "storage/casestore.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class CaseEditorTest : public QObject
{
    Q_OBJECT

private slots:
    void addValidCaseCreatesFile();
    void addFromEmpty();
    void invalidDataRejected();
    void autoAssignsUniqueValidKeys();
    void doesNotReuseKeyReferencedByHistory();
    void unreadableHistoryRejectsAddWithoutSaving();
    void noFreeKeysRejectsAddWithoutSaving();
    void corruptedFileRejected();
    void updateValidCaseAndReread();
    void updatePreservesProgressForMetadata();
    void updateStageChangeResetsProgress();
    void updateMissingRecordRejected();
    void updateInvalidDataRejected();
    void updateMissingFileRejected();
    void updateCorruptedFileRejected();
    void updateWriteErrorReportsSaveFailureAndKeepsFile();
    void removeExistingCase();
    void removeMissingKeyRejected();
    void removeMissingFileRejected();
    void removeCorruptedFileRejected();
};

namespace {

void buildInputs(QStringList &stageTexts, QStringList &optionTexts, QVector<qint16> &points,
                 QStringList &consequences, QStringList &explanations)
{
    stageTexts = {QStringLiteral("Этап 1"), QStringLiteral("Этап 2"), QStringLiteral("Этап 3")};
    optionTexts.clear();
    points.clear();
    consequences.clear();
    explanations.clear();
    for (int index = 0; index < 9; ++index) {
        optionTexts.append(QStringLiteral("Вариант %1").arg(index + 1));
        points.append(static_cast<qint16>(index % 3 == 0 ? 2 : (index % 3 == 1 ? 0 : -1)));
        consequences.append(QStringLiteral("Последствие %1").arg(index + 1));
        explanations.append(QStringLiteral("Пояснение %1").arg(index + 1));
    }
}

QByteArray readFileBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

QByteArray recordBytesAt(const QString &path, quint32 index)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    file.seek(game::BinaryLayout::headerSize
              + static_cast<qint64>(index) * game::BinaryLayout::recordSize);
    return file.read(game::BinaryLayout::recordSize);
}

game::CaseRecord makeStoredCase(const QString &key, const QString &title)
{
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    game::CaseRecord record;
    record.key = key;
    record.title = title;
    record.theme = QStringLiteral("тема");
    record.difficulty = 2;
    record.situation = QStringLiteral("Ситуация.");
    record.stageCount = 3;

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        game::Stage &stage = record.stages[static_cast<quint8>(stageIndex)];
        stage.text = stageTexts.at(stageIndex);
        for (int optionIndex = 0; optionIndex < 3; ++optionIndex) {
            const int index = stageIndex * 3 + optionIndex;
            game::Option &option = stage.options[static_cast<quint8>(optionIndex)];
            option.text = optionTexts.at(index);
            option.points = points.at(index);
            option.consequence = consequences.at(index);
            option.explanation = explanations.at(index);
        }
    }

    return record;
}

} // namespace

void CaseEditorTest::addValidCaseCreatesFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseEditor editor(path);

    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Контроль"),
                                                      QStringLiteral("тема"),
                                                      1,
                                                      QStringLiteral("Ситуация для проверки."),
                                                      stageTexts,
                                                      optionTexts,
                                                      points,
                                                      consequences,
                                                      explanations);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(QFileInfo::exists(path));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.validateStructure(&error), qPrintable(error));
    game::CaseRecord found;
    bool foundCase = false;
    QVERIFY2(store.forEachRecord([&](const game::CaseRecord &record, quint32) {
                 if (record.title == QStringLiteral("Контроль")) {
                     found = record;
                     foundCase = true;
                     return false;
                 }
                 return true;
             }, &error),
             qPrintable(error));
    QVERIFY(foundCase);
    const game::ValidationResult keyValidation = game::validateKey(found.key);
    QVERIFY2(keyValidation.ok(), qPrintable(keyValidation.firstMessage()));
    QCOMPARE(found.title, QStringLiteral("Контроль"));
}

void CaseEditorTest::addFromEmpty()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseEditor editor(path);

    QVERIFY(!QFileInfo::exists(path));
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Первый"),
                                                      QStringLiteral("тема"),
                                                      2,
                                                      QStringLiteral("Ситуация."),
                                                      stageTexts,
                                                      optionTexts,
                                                      points,
                                                      consequences,
                                                      explanations);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(QFileInfo::exists(path));
}

void CaseEditorTest::invalidDataRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseEditor editor(path);

    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);
    points[0] = 101;

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Контроль"),
                                                      QStringLiteral("тема"),
                                                      1,
                                                      QStringLiteral("Ситуация."),
                                                      stageTexts,
                                                      optionTexts,
                                                      points,
                                                      consequences,
                                                      explanations);
    QVERIFY(!result.ok);
    QVERIFY(!QFileInfo::exists(path));
}

void CaseEditorTest::autoAssignsUniqueValidKeys()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    QVERIFY2(editor.addCase(QStringLiteral("Контроль"),
                            QStringLiteral("тема"), 1, QStringLiteral("Ситуация."),
                            stageTexts, optionTexts, points, consequences, explanations).ok,
             "first add failed");
    QVERIFY2(editor.addCase(QStringLiteral("Контроль 2"),
                            QStringLiteral("тема"), 1, QStringLiteral("Ситуация."),
                            stageTexts, optionTexts, points, consequences, explanations).ok,
             "second add failed");

    QVector<QString> keys;
    QVERIFY2(store.forEachRecord([&](const game::CaseRecord &record, quint32) {
                 keys.append(game::normalizeKey(record.key));
                 return true;
             }, &error),
             qPrintable(error));
    QCOMPARE(keys.size(), 2);
    QVERIFY(keys.at(0) != keys.at(1));
    for (const QString &key : keys) {
        const game::ValidationResult keyValidation = game::validateKey(key);
        QVERIFY2(keyValidation.ok(), qPrintable(keyValidation.firstMessage()));
        QVERIFY(key.startsWith(QStringLiteral("CASE-")));
        QVERIFY(key != QStringLiteral("CASE-000"));
    }
}

void CaseEditorTest::doesNotReuseKeyReferencedByHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-001"), QStringLiteral("Старый")), &error),
             qPrintable(error));

    // Simulate a deleted case that still has a history record referencing CASE-001.
    const QString historyPath = game::AttemptHistoryStore::defaultPathForCasesPath(path);
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray historyJson = QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"attempt-1\",\n"
        "      \"savedAt\": \"2026-05-20T10:00:00Z\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Старый\",\n"
        "      \"caseTheme\": \"тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 1,\n"
        "      \"scoreMax\": 3,\n"
        "      \"percent\": 33,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [0, 0, 0],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\": 0, \"stageText\": \"Этап 1\", \"selectedOption\": {\"originalIndex\": 0, \"text\": \"Вариант 1\", \"points\": 1, \"consequence\": \"П1\", \"explanation\": \"О1\"}},\n"
        "        {\"stageIndex\": 1, \"stageText\": \"Этап 2\", \"selectedOption\": {\"originalIndex\": 0, \"text\": \"Вариант 1\", \"points\": 0, \"consequence\": \"П2\", \"explanation\": \"О2\"}},\n"
        "        {\"stageIndex\": 2, \"stageText\": \"Этап 3\", \"selectedOption\": {\"originalIndex\": 0, \"text\": \"Вариант 1\", \"points\": 0, \"consequence\": \"П3\", \"explanation\": \"О3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
    QVERIFY(historyFile.write(historyJson) == historyJson.size());
    historyFile.close();

    QVERIFY2(store.remove(QStringLiteral("CASE-001"), &error), qPrintable(error));

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Новый"),
                                                      QStringLiteral("тема"), 1, QStringLiteral("Ситуация."),
                                                      stageTexts, optionTexts, points, consequences, explanations);
    QVERIFY2(result.ok, qPrintable(result.message));

    QVector<QString> keys;
    QVERIFY2(store.forEachRecord([&](const game::CaseRecord &record, quint32) {
                 keys.append(game::normalizeKey(record.key));
                 return true;
             }, &error),
             qPrintable(error));
    QCOMPARE(keys.size(), 1);
    QCOMPARE(keys.first(), QStringLiteral("CASE-002"));
}

void CaseEditorTest::unreadableHistoryRejectsAddWithoutSaving()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const QByteArray before = readFileBytes(path);

    const QString historyPath = game::AttemptHistoryStore::defaultPathForCasesPath(path);
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    historyFile.write("{broken json");
    historyFile.close();

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Новый"),
                                                      QStringLiteral("тема"), 1, QStringLiteral("Ситуация."),
                                                      stageTexts, optionTexts, points, consequences, explanations);
    QVERIFY(!result.ok);
    QVERIFY(result.message.contains(QStringLiteral("попыт"), Qt::CaseInsensitive));
    QCOMPARE(readFileBytes(path), before);
}

void CaseEditorTest::noFreeKeysRejectsAddWithoutSaving()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    for (int number = 1; number <= 999; ++number) {
        QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-%1").arg(number, 3, 10, QLatin1Char('0')),
                                          QStringLiteral("Кейс %1").arg(number)),
                           &error),
                 qPrintable(error));
    }
    const QByteArray before = readFileBytes(path);

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Лишний"),
                                                      QStringLiteral("тема"), 1, QStringLiteral("Ситуация."),
                                                      stageTexts, optionTexts, points, consequences, explanations);
    QVERIFY(!result.ok);
    QVERIFY(result.message.contains(QStringLiteral("предел количества кейсов"), Qt::CaseInsensitive));
    QCOMPARE(readFileBytes(path), before);
}

void CaseEditorTest::corruptedFileRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    corrupted[0] = 'X';
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(file.write(corrupted) == corrupted.size());
    file.close();

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseAddResult result = editor.addCase(QStringLiteral("Контроль"),
                                                      QStringLiteral("тема"),
                                                      1,
                                                      QStringLiteral("Ситуация."),
                                                      stageTexts,
                                                      optionTexts,
                                                      points,
                                                      consequences,
                                                      explanations);
    QVERIFY(!result.ok);
    QCOMPARE(readFileBytes(path), corrupted);
}

void CaseEditorTest::updateValidCaseAndReread()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Старое")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-900"), QStringLiteral("Вторая")), &error),
             qPrintable(error));

    const QByteArray secondBefore = recordBytesAt(path, 1);

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            QStringLiteral("Новое"),
                                                            QStringLiteral("другая тема"),
                                                            3,
                                                            QStringLiteral("Новая ситуация."),
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY2(result.ok, qPrintable(result.message));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QCOMPARE(found.key, QStringLiteral("CASE-005"));
    QCOMPARE(found.title, QStringLiteral("Новое"));
    QCOMPARE(found.theme, QStringLiteral("другая тема"));
    QCOMPARE(found.difficulty, quint8(3));
    QCOMPARE(found.situation, QStringLiteral("Новая ситуация."));
    QCOMPARE(recordBytesAt(path, 1), secondBefore);
}

void CaseEditorTest::updatePreservesProgressForMetadata()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    game::CaseRecord original = makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Старое"));
    original.progress.attempts = 2;
    original.progress.lastScore = 4;
    original.progress.bestPercent = 50;
    original.progress.completed = 1;
    original.progress.chosenOptions = {0, 1, 2};
    QVERIFY2(store.add(original, &error), qPrintable(error));

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            QStringLiteral("Новое название"),
                                                            original.theme,
                                                            original.difficulty,
                                                            original.situation,
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY2(result.ok, qPrintable(result.message));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Новое название"));
    QCOMPARE(found.progress.attempts, original.progress.attempts);
    QCOMPARE(found.progress.lastScore, original.progress.lastScore);
    QCOMPARE(found.progress.bestPercent, original.progress.bestPercent);
    QCOMPARE(found.progress.completed, original.progress.completed);
    QCOMPARE(found.progress.chosenOptions, original.progress.chosenOptions);
}

void CaseEditorTest::updateStageChangeResetsProgress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    game::CaseRecord original = makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Старое"));
    original.progress.attempts = 2;
    original.progress.lastScore = 4;
    original.progress.bestPercent = 50;
    original.progress.completed = 1;
    original.progress.chosenOptions = {0, 1, 2};
    QVERIFY2(store.add(original, &error), qPrintable(error));

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);
    points[0] = 3;

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            original.title,
                                                            original.theme,
                                                            original.difficulty,
                                                            original.situation,
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY2(result.ok, qPrintable(result.message));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QCOMPARE(found.stages[0].options[0].points, qint16(3));
    QCOMPARE(found.progress.attempts, quint16(0));
    QCOMPARE(found.progress.lastScore, qint32(0));
    QCOMPARE(found.progress.bestPercent, quint8(0));
    QCOMPARE(found.progress.completed, quint8(0));
    const std::array<quint8, 3> expectedChoices{0, 0, 0};
    QCOMPARE(found.progress.chosenOptions, expectedChoices);
}

void CaseEditorTest::updateMissingRecordRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const QByteArray before = readFileBytes(path);
    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-404"),
                                                            QStringLiteral("Отсутствует"),
                                                            QStringLiteral("тема"),
                                                            2,
                                                            QStringLiteral("Ситуация."),
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QCOMPARE(readFileBytes(path), before);
}

void CaseEditorTest::updateInvalidDataRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Старое")), &error),
             qPrintable(error));

    const QByteArray before = readFileBytes(path);
    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);
    points[0] = 101;

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            QStringLiteral("Новое"),
                                                            QStringLiteral("тема"),
                                                            2,
                                                            QStringLiteral("Ситуация."),
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QCOMPARE(readFileBytes(path), before);
}

void CaseEditorTest::updateMissingFileRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    QVERIFY(!QFileInfo::exists(path));

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            QStringLiteral("Новое"),
                                                            QStringLiteral("тема"),
                                                            2,
                                                            QStringLiteral("Ситуация."),
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void CaseEditorTest::updateCorruptedFileRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Старое")), &error),
             qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    corrupted[0] = 'X';
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(file.write(corrupted) == corrupted.size());
    file.close();

    game::CaseEditor editor(path);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-005"),
                                                            QStringLiteral("Новое"),
                                                            QStringLiteral("тема"),
                                                            2,
                                                            QStringLiteral("Ситуация."),
                                                            stageTexts,
                                                            optionTexts,
                                                            points,
                                                            consequences,
                                                            explanations);
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QCOMPARE(readFileBytes(path), corrupted);
}

void CaseEditorTest::updateWriteErrorReportsSaveFailureAndKeepsFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString dirPath = directory.path();
    const QString path = directory.filePath(QStringLiteral("cases.bin"));

    // Encrypted store reproduces the reported case: findByKey() needs a temp file for decryption,
    // so a read-only directory causes an access error (not "not found").
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");
    game::CaseStore store(path, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-001"), QStringLiteral("Старый")), &error), qPrintable(error));
    const QByteArray before = readFileBytes(path);

    // Make directory read-only: encrypted read/update cannot create temp files.
    QFile dirAsFile(dirPath);
    QVERIFY(dirAsFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner));

    game::CaseEditor editor(path, &key);
    QStringList stageTexts;
    QStringList optionTexts;
    QVector<qint16> points;
    QStringList consequences;
    QStringList explanations;
    buildInputs(stageTexts, optionTexts, points, consequences, explanations);

    const game::CaseUpdateResult result = editor.updateCase(QStringLiteral("CASE-001"),
                                                            QStringLiteral("Новый"),
                                                            QStringLiteral("тема"), 1,
                                                            QStringLiteral("Ситуация."),
                                                            stageTexts, optionTexts, points,
                                                            consequences, explanations);

    // Restore permissions for cleanup/assertions.
    QVERIFY(dirAsFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    QVERIFY(!result.ok);
    QVERIFY2(result.message.contains(QStringLiteral("сохран"), Qt::CaseInsensitive), qPrintable(result.message));
    QVERIFY2(!result.message.contains(QStringLiteral("найти выбранный кейс"), Qt::CaseInsensitive), qPrintable(result.message));
    QCOMPARE(readFileBytes(path), before);

    game::CaseRecord after;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &after, &error), qPrintable(error));
    QCOMPARE(after.title, QStringLiteral("Старый"));
}

void CaseEditorTest::removeExistingCase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Первая")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-900"), QStringLiteral("Вторая")), &error),
             qPrintable(error));

    const QByteArray remainingBefore = recordBytesAt(path, 1);

    game::CaseEditor editor(path);
    const game::CaseRemoveResult result = editor.removeCase(QStringLiteral("CASE-005"));
    QVERIFY2(result.ok, qPrintable(result.message));

    game::CaseRecord found;
    QVERIFY(!store.findByKey(QStringLiteral("CASE-005"), &found, &error));
    QVERIFY2(store.findByKey(QStringLiteral("CASE-900"), &found, &error), qPrintable(error));
    QCOMPARE(found.key, QStringLiteral("CASE-900"));
    QCOMPARE(found.title, QStringLiteral("Вторая"));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(1));
    QCOMPARE(recordBytesAt(path, 0), remainingBefore);
}

void CaseEditorTest::removeMissingKeyRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Первая")), &error),
             qPrintable(error));

    const QByteArray before = readFileBytes(path);
    game::CaseEditor editor(path);
    const game::CaseRemoveResult result = editor.removeCase(QStringLiteral("CASE-404"));
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QCOMPARE(readFileBytes(path), before);
}

void CaseEditorTest::removeMissingFileRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    QVERIFY(!QFileInfo::exists(path));

    game::CaseEditor editor(path);
    const game::CaseRemoveResult result = editor.removeCase(QStringLiteral("CASE-005"));
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void CaseEditorTest::removeCorruptedFileRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeStoredCase(QStringLiteral("CASE-005"), QStringLiteral("Первая")), &error),
             qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    corrupted[0] = 'X';
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(file.write(corrupted) == corrupted.size());
    file.close();

    game::CaseEditor editor(path);
    const game::CaseRemoveResult result = editor.removeCase(QStringLiteral("CASE-005"));
    QVERIFY(!result.ok);
    QVERIFY(!result.message.isEmpty());
    QCOMPARE(readFileBytes(path), corrupted);
}

QTEST_GUILESS_MAIN(CaseEditorTest)

#include "caseeditor_tests.moc"
