#include "core/gameplay.h"
#include "io/binarycodec.h"
#include "storage/casestore.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <array>

class GameplayTest : public QObject
{
    Q_OBJECT

private slots:
    void partialSessionRejected();
    void cancelBeforeFinishKeepsDatabase();
    void invalidOperationsRejected();
    void finalResultCalculation();
    void percentBounds();
    void bestPercentPreserved();
    void saveAndReadProgress();
    void savePreservesCaseContent();
    void corruptedDatabaseNotReplaced();
    void missingDatabaseNotCreated();
    void attemptsLimitRejected();
};

namespace {

game::CaseRecord makeCase(const QString &key = QStringLiteral("CASE-010"))
{
    game::CaseRecord record;
    record.key = key;
    record.title = QStringLiteral("Учебный кейс для прохождения");
    record.theme = QStringLiteral("контроль");
    record.difficulty = 2;
    record.situation = QStringLiteral("Учебная ситуация для проверки игрового сценария.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Первый этап");
    record.stages[0].options[0] = {QStringLiteral("Верный вариант"), 2,
                                   QStringLiteral("Выбор верный."),
                                   QStringLiteral("Проверка снижает риск.")};
    record.stages[0].options[1] = {QStringLiteral("Нейтральный вариант"), 0,
                                   QStringLiteral("Выбор нейтральный."),
                                   QStringLiteral("Проверка не выполнена.")};
    record.stages[0].options[2] = {QStringLiteral("Рискованный вариант"), -1,
                                   QStringLiteral("Выбор рискованный."),
                                   QStringLiteral("Риск сохраняется.")};

    record.stages[1].text = QStringLiteral("Второй этап");
    record.stages[1].options[0] = {QStringLiteral("Верный вариант"), 2,
                                   QStringLiteral("Выбор верный."),
                                   QStringLiteral("Проверка снижает риск.")};
    record.stages[1].options[1] = {QStringLiteral("Нейтральный вариант"), 1,
                                   QStringLiteral("Выбор частичный."),
                                   QStringLiteral("Проверка выполнена частично.")};
    record.stages[1].options[2] = {QStringLiteral("Рискованный вариант"), -1,
                                   QStringLiteral("Выбор рискованный."),
                                   QStringLiteral("Риск сохраняется.")};

    record.stages[2].text = QStringLiteral("Третий этап");
    record.stages[2].options[0] = {QStringLiteral("Верный вариант"), 4,
                                   QStringLiteral("Выбор верный."),
                                   QStringLiteral("Проверка завершена.")};
    record.stages[2].options[1] = {QStringLiteral("Нейтральный вариант"), 0,
                                   QStringLiteral("Выбор нейтральный."),
                                   QStringLiteral("Проверка не завершена.")};
    record.stages[2].options[2] = {QStringLiteral("Рискованный вариант"), -2,
                                   QStringLiteral("Выбор рискованный."),
                                   QStringLiteral("Риск сохраняется.")};

    return record;
}

bool play(game::GameSession *session, const std::array<int, 3> &choices, QString *error)
{
    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        game::GameAnswer answer;
        if (!session->selectOption(choices[static_cast<std::size_t>(stageIndex)], &answer, error)) {
            return false;
        }
        if (stageIndex < 2 && !session->advance(error)) {
            return false;
        }
    }
    return session->isFinished();
}

QByteArray readFileBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

bool writeFileBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(bytes) == bytes.size();
}

} // namespace

void GameplayTest::partialSessionRejected()
{
    game::GameSession session(makeCase());
    QVERIFY(!session.isFinished());
    QCOMPARE(session.currentStageIndex(), 0);
    QCOMPARE(session.maximumScore(), qint64(8));

    QString error;
    QVERIFY2(session.selectOption(0, nullptr, &error), qPrintable(error));
    QVERIFY(session.currentStageAnswered());
    QCOMPARE(session.selectedScore(), qint64(2));
    QVERIFY2(session.advance(&error), qPrintable(error));
    QCOMPARE(session.currentStageIndex(), 1);

    game::GameAnswer answer;
    QVERIFY2(session.selectOption(1, &answer, &error), qPrintable(error));
    QVERIFY(!answer.caseFinished);
    QVERIFY(!session.isFinished());

    game::GameResult result;
    QVERIFY(!session.buildResult(game::Progress(), &result));
    QVERIFY(!result.ok);
    QVERIFY(result.message.contains(QStringLiteral("не завершено")));
}

void GameplayTest::cancelBeforeFinishKeepsDatabase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));
    const QByteArray before = readFileBytes(path);

    game::GameSession session(original);
    QVERIFY2(session.selectOption(0, nullptr, &error), qPrintable(error));
    QVERIFY2(session.advance(&error), qPrintable(error));
    QVERIFY2(session.selectOption(1, nullptr, &error), qPrintable(error));
    QVERIFY(!session.isFinished());

    game::GameResult result;
    QVERIFY(!session.buildResult(original.progress, &result));
    QCOMPARE(readFileBytes(path), before);
}

void GameplayTest::invalidOperationsRejected()
{
    game::GameSession session(makeCase());
    QString error;

    QVERIFY(!session.advance(&error));
    QVERIFY(!error.isEmpty());

    QVERIFY(!session.selectOption(-1, nullptr, &error));
    QVERIFY(!session.selectOption(3, nullptr, &error));

    QVERIFY2(session.selectOption(0, nullptr, &error), qPrintable(error));
    QVERIFY(!session.selectOption(1, nullptr, &error));
    QVERIFY2(session.advance(&error), qPrintable(error));
    QVERIFY2(session.selectOption(0, nullptr, &error), qPrintable(error));
    QVERIFY2(session.advance(&error), qPrintable(error));
    QVERIFY2(session.selectOption(0, nullptr, &error), qPrintable(error));
    QVERIFY(session.isFinished());
    QVERIFY(!session.advance(&error));
}

void GameplayTest::finalResultCalculation()
{
    game::GameSession session(makeCase());
    QString error;
    QVERIFY2(play(&session, {0, 1, 2}, &error), qPrintable(error));

    QCOMPARE(session.selectedScore(), qint64(1));
    QCOMPARE(session.maximumScore(), qint64(8));

    game::GameResult result;
    QVERIFY2(session.buildResult(game::Progress(), &result), qPrintable(result.message));
    QVERIFY(result.ok);
    QCOMPARE(result.score, qint64(1));
    QCOMPARE(result.maximum, qint64(8));
    QCOMPARE(result.percent, 13);
    QCOMPARE(result.progress.attempts, quint16(1));
    QCOMPARE(result.progress.lastScore, qint32(1));
    QCOMPARE(result.progress.bestPercent, quint8(13));
    QCOMPARE(result.progress.completed, quint8(1));
    QCOMPARE(result.progress.chosenOptions, (std::array<quint8, 3>{0, 1, 2}));
}

void GameplayTest::percentBounds()
{
    game::GameSession perfect(makeCase());
    QString error;
    QVERIFY2(play(&perfect, {0, 0, 0}, &error), qPrintable(error));

    game::GameResult perfectResult;
    QVERIFY2(perfect.buildResult(game::Progress(), &perfectResult), qPrintable(perfectResult.message));
    QCOMPARE(perfectResult.score, qint64(8));
    QCOMPARE(perfectResult.percent, 100);

    game::GameSession negative(makeCase());
    QVERIFY2(play(&negative, {2, 2, 2}, &error), qPrintable(error));

    game::GameResult negativeResult;
    QVERIFY2(negative.buildResult(game::Progress(), &negativeResult),
             qPrintable(negativeResult.message));
    QCOMPARE(negativeResult.score, qint64(-4));
    QCOMPARE(negativeResult.percent, 0);
    QCOMPARE(negativeResult.progress.lastScore, qint32(-4));
    QCOMPARE(negativeResult.progress.bestPercent, quint8(0));
}

void GameplayTest::bestPercentPreserved()
{
    game::Progress previous;
    previous.attempts = 1;
    previous.lastScore = 1;
    previous.bestPercent = 13;
    previous.completed = 1;
    previous.chosenOptions = {0, 1, 2};

    game::GameSession session(makeCase());
    QString error;
    QVERIFY2(play(&session, {0, 0, 0}, &error), qPrintable(error));

    game::GameResult result;
    QVERIFY2(session.buildResult(previous, &result), qPrintable(result.message));
    QCOMPARE(result.progress.attempts, quint16(2));
    QCOMPARE(result.progress.lastScore, qint32(8));
    QCOMPARE(result.progress.bestPercent, quint8(100));
    QCOMPARE(result.progress.completed, quint8(1));

    game::GameSession weak(makeCase());
    QVERIFY2(play(&weak, {2, 2, 2}, &error), qPrintable(error));

    game::GameResult weakResult;
    QVERIFY2(weak.buildResult(result.progress, &weakResult), qPrintable(weakResult.message));
    QCOMPARE(weakResult.progress.attempts, quint16(3));
    QCOMPARE(weakResult.progress.lastScore, qint32(-4));
    QCOMPARE(weakResult.progress.bestPercent, quint8(100));
}

void GameplayTest::saveAndReadProgress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));

    game::GameSession first(original);
    QVERIFY2(play(&first, {0, 0, 0}, &error), qPrintable(error));

    game::GameResult firstResult;
    QVERIFY2(first.buildResult(original.progress, &firstResult),
             qPrintable(firstResult.message));
    QVERIFY2(store.updateProgress(original.key, firstResult.progress, &error), qPrintable(error));

    game::CaseRecord loaded;
    QVERIFY2(store.findByKey(original.key, &loaded, &error), qPrintable(error));
    QCOMPARE(loaded.progress.attempts, quint16(1));
    QCOMPARE(loaded.progress.lastScore, qint32(8));
    QCOMPARE(loaded.progress.bestPercent, quint8(100));
    QCOMPARE(loaded.progress.completed, quint8(1));
    QCOMPARE(loaded.progress.chosenOptions, (std::array<quint8, 3>{0, 0, 0}));

    game::GameSession second(loaded);
    QVERIFY2(play(&second, {2, 2, 2}, &error), qPrintable(error));

    game::GameResult secondResult;
    QVERIFY2(second.buildResult(loaded.progress, &secondResult),
             qPrintable(secondResult.message));
    QVERIFY2(store.updateProgress(loaded.key, secondResult.progress, &error), qPrintable(error));

    game::CaseRecord reloaded;
    QVERIFY2(store.findByKey(loaded.key, &reloaded, &error), qPrintable(error));
    QCOMPARE(reloaded.progress.attempts, quint16(2));
    QCOMPARE(reloaded.progress.lastScore, qint32(-4));
    QCOMPARE(reloaded.progress.bestPercent, quint8(100));
    QCOMPARE(reloaded.progress.completed, quint8(1));
    QCOMPARE(reloaded.progress.chosenOptions, (std::array<quint8, 3>{2, 2, 2}));
}

void GameplayTest::savePreservesCaseContent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));

    const QByteArray before = readFileBytes(path);
    QVERIFY(!before.isEmpty());

    game::GameSession session(original);
    QVERIFY2(play(&session, {0, 1, 2}, &error), qPrintable(error));

    game::GameResult result;
    QVERIFY2(session.buildResult(original.progress, &result), qPrintable(result.message));
    QVERIFY2(store.updateProgress(original.key, result.progress, &error), qPrintable(error));

    const QByteArray after = readFileBytes(path);
    QCOMPARE(after.size(), before.size());

    const int progressStart = game::BinaryLayout::headerSize
            + game::BinaryLayout::progressOffset;
    const int progressEnd = progressStart + game::BinaryLayout::progressSize;
    QCOMPARE(after.left(progressStart), before.left(progressStart));
    QCOMPARE(after.mid(progressEnd), before.mid(progressEnd));
    QVERIFY(after.mid(progressStart, game::BinaryLayout::progressSize)
            != before.mid(progressStart, game::BinaryLayout::progressSize));
}

void GameplayTest::corruptedDatabaseNotReplaced()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    QVERIFY(!corrupted.isEmpty());
    corrupted[0] = 'X';
    QVERIFY(writeFileBytes(path, corrupted));

    game::GameSession session(original);
    QVERIFY2(play(&session, {0, 0, 0}, &error), qPrintable(error));

    game::GameResult result;
    QVERIFY2(session.buildResult(original.progress, &result), qPrintable(result.message));

    QVERIFY(!store.updateProgress(original.key, result.progress, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(readFileBytes(path), corrupted);
}

void GameplayTest::missingDatabaseNotCreated()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    QVERIFY(!QFileInfo::exists(path));

    game::Progress progress;
    progress.attempts = 1;
    progress.lastScore = 8;
    progress.bestPercent = 100;
    progress.completed = 1;
    progress.chosenOptions = {0, 0, 0};

    game::CaseStore store(path);
    QString error;
    QVERIFY(!store.updateProgress(QStringLiteral("CASE-010"), progress, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void GameplayTest::attemptsLimitRejected()
{
    game::GameSession session(makeCase());
    QString error;
    QVERIFY2(play(&session, {0, 0, 0}, &error), qPrintable(error));

    game::Progress previous;
    previous.attempts = 65535;
    previous.lastScore = 0;
    previous.bestPercent = 50;
    previous.completed = 1;
    previous.chosenOptions = {0, 0, 0};

    game::GameResult result;
    QVERIFY(!session.buildResult(previous, &result));
    QVERIFY(!result.ok);
    QVERIFY(result.message.contains(QStringLiteral("предел")));
    QCOMPARE(result.progress.attempts, quint16(0));
}

QTEST_MAIN(GameplayTest)
#include "gameplay_tests.moc"
