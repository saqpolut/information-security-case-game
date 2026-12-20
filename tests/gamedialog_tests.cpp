#include "storage/attempthistory.h"
#include "storage/casestore.h"
#include "storage/selectedstore.h"
#include "ui/caseview.h"
#include "ui/gamedialog.h"
#include "ui/optionshuffle.h"
#include "security/dataprotection.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <deque>

namespace {

QByteArray testKey()
{
    return QByteArray("0123456789abcdef0123456789abcdef");
}

game::CaseRecord makeCase()
{
    game::CaseRecord record;
    record.key = QStringLiteral("CASE-001");
    record.title = QStringLiteral("Тестовый кейс");
    record.theme = QStringLiteral("тема");
    record.difficulty = 2;
    record.situation = QStringLiteral("Ситуация.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Этап 1");
    record.stages[0].options[0] = {QStringLiteral("S1-A"), -3, QStringLiteral("C1-A"), QStringLiteral("E1-A")};
    record.stages[0].options[1] = {QStringLiteral("S1-B"), 7, QStringLiteral("C1-B"), QStringLiteral("E1-B")};
    record.stages[0].options[2] = {QStringLiteral("S1-C"), 2, QStringLiteral("C1-C"), QStringLiteral("E1-C")};

    record.stages[1].text = QStringLiteral("Этап 2");
    record.stages[1].options[0] = {QStringLiteral("S2-A"), 5, QStringLiteral("C2-A"), QStringLiteral("E2-A")};
    record.stages[1].options[1] = {QStringLiteral("S2-B"), -1, QStringLiteral("C2-B"), QStringLiteral("E2-B")};
    record.stages[1].options[2] = {QStringLiteral("S2-C"), 0, QStringLiteral("C2-C"), QStringLiteral("E2-C")};

    record.stages[2].text = QStringLiteral("Этап 3");
    record.stages[2].options[0] = {QStringLiteral("S3-A"), 1, QStringLiteral("C3-A"), QStringLiteral("E3-A")};
    record.stages[2].options[1] = {QStringLiteral("S3-B"), 4, QStringLiteral("C3-B"), QStringLiteral("E3-B")};
    record.stages[2].options[2] = {QStringLiteral("S3-C"), -2, QStringLiteral("C3-C"), QStringLiteral("E3-C")};

    return record;
}

GameDialog::RandomPick pickSequence(std::deque<int> values)
{
    return [values = std::move(values)](int bound) mutable {
        if (values.empty()) {
            return 0;
        }
        const int value = values.front();
        values.pop_front();
        if (value < 0) {
            return 0;
        }
        if (value >= bound) {
            return bound - 1;
        }
        return value;
    };
}

} // namespace

class GameDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void showsThemeAndDifficultyOnSeparateLines();
    void shuffledOrderIsPermutationAndDeterministic();
    void mapsDisplayedChoiceToOriginalOption();
    void savesHistoryAfterProgress();
    void progressSaveFailureDoesNotWriteHistory();
    void historyFailureAllowsRetryWithoutIncrementingAttempts();
};

void GameDialogTest::showsThemeAndDifficultyOnSeparateLines()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));

    GameDialog dialog(path, original, pickSequence({0, 0, 0, 0, 0, 0}));
    const auto labels = dialog.findChildren<QLabel *>();
    bool found = false;
    for (QLabel *label : labels) {
        const QString t = label->text();
        if (t.contains(QStringLiteral("Тема: тема"))
            && t.contains(QStringLiteral("Сложность: 2"))) {
            // Must be on separate lines (HTML <br>), not "Тема: ...; сложность: ..."
            QVERIFY2(t.contains(QStringLiteral("<br>Сложность: 2")),
                     qPrintable(t));
            QVERIFY2(!t.contains(QStringLiteral("; сложность:")),
                     qPrintable(t));
            found = true;
            break;
        }
    }
    QVERIFY2(found, "Header label with theme/difficulty not found");
}

void GameDialogTest::shuffledOrderIsPermutationAndDeterministic()
{
    std::deque<int> picks{0, 1, 1, 1, 2, 0};
    const auto orderA = game::buildCaseDisplayOrder(pickSequence(picks));
    const auto orderB = game::buildCaseDisplayOrder(pickSequence(std::deque<int>{0, 1, 1, 1, 2, 0}));

    QCOMPARE(orderA, orderB);

    const std::array<std::array<quint8, 3>, 3> expected{{
        std::array<quint8, 3>{2, 1, 0},
        std::array<quint8, 3>{0, 2, 1},
        std::array<quint8, 3>{1, 0, 2}
    }};
    QCOMPARE(orderA, expected);

    for (const auto &stageOrder : orderA) {
        std::array<bool, 3> seen{false, false, false};
        for (quint8 value : stageOrder) {
            QVERIFY(value < 3);
            QVERIFY(!seen[value]);
            seen[value] = true;
        }
    }
}

void GameDialogTest::mapsDisplayedChoiceToOriginalOption()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const game::CaseRecord original = makeCase();
    QVERIFY2(store.add(original, &error), qPrintable(error));

    // Stage 0 picks [0,1] => [2,1,0]
    // Stage 1 picks [1,1] => [0,2,1]
    // Stage 2 picks [2,0] => [1,2,0]
    GameDialog dialog(path, original, pickSequence({0, 1, 1, 1, 2, 0}));

    const std::array<std::array<quint8, 3>, 3> expected{{
        std::array<quint8, 3>{2, 1, 0},
        std::array<quint8, 3>{0, 2, 1},
        std::array<quint8, 3>{1, 0, 2}
    }};
    QCOMPARE(dialog.displayOrderForStage(0), expected[0]);
    QCOMPARE(dialog.displayOrderForStage(1), expected[1]);
    QCOMPARE(dialog.displayOrderForStage(2), expected[2]);

    const auto options = dialog.findChildren<QRadioButton *>();
    QCOMPARE(options.size(), 3);
    auto *answerButton = dialog.findChild<QPushButton *>(QString());
    QVERIFY(answerButton != nullptr);

    // Find buttons by text to be robust.
    QPushButton *answer = nullptr;
    QPushButton *action = nullptr;
    QPushButton *closeButton = nullptr;
    const auto buttons = dialog.findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        if (button->text() == QStringLiteral("Ответить")) {
            answer = button;
        } else if (button->text() == QStringLiteral("Далее")
                   || button->text() == QStringLiteral("Показать итог")
                   || button->text() == QStringLiteral("Повторить сохранение")) {
            action = button;
        } else if (button->text() == QStringLiteral("Закрыть")) {
            closeButton = button;
        }
    }
    QVERIFY(answer);
    QVERIFY(action);
    QVERIFY(closeButton);

    // Stage 1 display [2,1,0]. Pick displayed index 0 => original 2 (S1-C, +2).
    QCOMPARE(options.at(0)->text(), QStringLiteral("S1-C"));
    QCOMPARE(options.at(1)->text(), QStringLiteral("S1-B"));
    QCOMPARE(options.at(2)->text(), QStringLiteral("S1-A"));
    options.at(0)->setChecked(true);
    answer->click();
    // Feedback must correspond to original option 2.
    bool sawPoints = false;
    bool sawConsequence = false;
    bool sawExplanation = false;
    for (QLabel *label : dialog.findChildren<QLabel *>()) {
        if (label->text() == QStringLiteral("Баллы: +2")) {
            sawPoints = true;
        }
        if (label->text() == QStringLiteral("Последствие: C1-C")) {
            sawConsequence = true;
        }
        if (label->text() == QStringLiteral("Объяснение: E1-C")) {
            sawExplanation = true;
        }
    }
    QVERIFY(sawPoints);
    QVERIFY(sawConsequence);
    QVERIFY(sawExplanation);
    QCOMPARE(action->text(), QStringLiteral("Далее"));
    action->click();

    // Stage 2 display [0,2,1]. Pick displayed index 2 => original 1 (S2-B, -1).
    QCOMPARE(options.at(0)->text(), QStringLiteral("S2-A"));
    QCOMPARE(options.at(1)->text(), QStringLiteral("S2-C"));
    QCOMPARE(options.at(2)->text(), QStringLiteral("S2-B"));
    options.at(2)->setChecked(true);
    answer->click();
    sawPoints = false;
    sawConsequence = false;
    sawExplanation = false;
    for (QLabel *label : dialog.findChildren<QLabel *>()) {
        if (label->text() == QStringLiteral("Баллы: -1")) {
            sawPoints = true;
        }
        if (label->text() == QStringLiteral("Последствие: C2-B")) {
            sawConsequence = true;
        }
        if (label->text() == QStringLiteral("Объяснение: E2-B")) {
            sawExplanation = true;
        }
    }
    QVERIFY(sawPoints);
    QVERIFY(sawConsequence);
    QVERIFY(sawExplanation);
    action->click();

    // Stage 3 display [1,0,2]. Pick displayed index 1 => original 0 (S3-A, +1).
    QCOMPARE(options.at(0)->text(), QStringLiteral("S3-B"));
    QCOMPARE(options.at(1)->text(), QStringLiteral("S3-A"));
    QCOMPARE(options.at(2)->text(), QStringLiteral("S3-C"));
    options.at(1)->setChecked(true);
    answer->click();
    sawPoints = false;
    for (QLabel *label : dialog.findChildren<QLabel *>()) {
        if (label->text() == QStringLiteral("Баллы: +1")) {
            sawPoints = true;
        }
    }
    QVERIFY(sawPoints);
    QCOMPARE(action->text(), QStringLiteral("Показать итог"));
    action->click();

    QVERIFY(dialog.saved());

    game::CaseRecord saved;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &saved, &error), qPrintable(error));
    QCOMPARE(saved.progress.attempts, static_cast<quint16>(1));
    QCOMPARE(saved.progress.completed, static_cast<quint8>(1));
    QCOMPARE(saved.progress.lastScore, static_cast<qint32>(2)); // 2 + (-1) + 1
    QCOMPARE(saved.progress.chosenOptions[0], static_cast<quint8>(2));
    QCOMPARE(saved.progress.chosenOptions[1], static_cast<quint8>(1));
    QCOMPARE(saved.progress.chosenOptions[2], static_cast<quint8>(0));
}

void GameDialogTest::savesHistoryAfterProgress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    const QString historyPath = directory.filePath(QStringLiteral("case_attempts.json"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(), &error), qPrintable(error));

    const QByteArray key = testKey();
    GameDialog dialog(path, makeCase(), pickSequence({0, 1, 1, 1, 2, 0}), nullptr, historyPath, &key);
    const auto options = dialog.findChildren<QRadioButton *>();
    QPushButton *answer = nullptr;
    QPushButton *action = nullptr;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Ответить")) answer = button;
        if (button->text() == QStringLiteral("Далее") || button->text() == QStringLiteral("Показать итог")) action = button;
    }
    QVERIFY(answer && action);

    options.at(0)->setChecked(true); // stage1 displayed 0 -> original 2
    answer->click(); action->click();
    options.at(2)->setChecked(true); // stage2 displayed 2 -> original 1
    answer->click(); action->click();
    options.at(1)->setChecked(true); // stage3 displayed 1 -> original 0
    answer->click(); action->click();

    QVERIFY(dialog.saved());

    game::CaseRecord saved;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &saved, &error), qPrintable(error));
    QCOMPARE(saved.progress.attempts, static_cast<quint16>(1));
    QCOMPARE(saved.progress.lastScore, static_cast<qint32>(2));
    QCOMPARE(saved.progress.bestPercent, static_cast<quint8>(13));

    game::AttemptHistoryStore history(historyPath, &key);
    QVector<game::CaseAttemptRecord> attempts;
    QVERIFY2(history.load(&attempts, &error), qPrintable(error));
    QCOMPARE(attempts.size(), 1);
    const game::CaseAttemptRecord &attempt = attempts.first();
    QVERIFY(!attempt.attemptId.isEmpty());
    QVERIFY(QDateTime::fromString(attempt.savedAtIso8601, Qt::ISODate).isValid());
    QCOMPARE(attempt.caseKey, QStringLiteral("CASE-001"));
    QCOMPARE(attempt.caseTitle, QStringLiteral("Тестовый кейс"));
    QCOMPARE(attempt.caseTheme, QStringLiteral("тема"));
    QCOMPARE(attempt.caseDifficulty, static_cast<quint8>(2));
    QCOMPARE(attempt.attemptNumber, static_cast<quint16>(1));
    QCOMPARE(attempt.scoreRaw, static_cast<qint32>(2));
    QCOMPARE(attempt.scoreMax, static_cast<qint64>(16));
    QCOMPARE(attempt.percent, 13);
    QVERIFY(attempt.completed);
    QCOMPARE(attempt.chosenOptions[0], static_cast<quint8>(2));
    QCOMPARE(attempt.chosenOptions[1], static_cast<quint8>(1));
    QCOMPARE(attempt.chosenOptions[2], static_cast<quint8>(0));
    // Snapshot keeps selected option text/points even though it's not looked up from cases.bin.
    QCOMPARE(attempt.stages[0].selectedOption.text, QStringLiteral("S1-C"));
    QCOMPARE(attempt.stages[0].selectedOption.points, static_cast<qint16>(2));
    QCOMPARE(attempt.stages[1].selectedOption.text, QStringLiteral("S2-B"));
    QCOMPARE(attempt.stages[2].selectedOption.text, QStringLiteral("S3-A"));

    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));
    game::SelectedStore selection(path, selectedPath, &key);
    QVERIFY2(selection.rebuild(&error), qPrintable(error));

    game::CaseStore reopened(path, &key);
    game::CaseRecord afterRestart;
    QVERIFY2(reopened.findByKey(QStringLiteral("CASE-001"), &afterRestart, &error), qPrintable(error));
    QCOMPARE(afterRestart.progress.attempts, static_cast<quint16>(1));

    game::CaseView selectedView(selectedPath, &key);
    const game::CaseRequestResult selectedResult = selectedView.find(QStringLiteral("CASE-001"));
    QCOMPARE(selectedResult.status, game::CaseRequestStatus::Ok);
    QCOMPARE(selectedResult.records.size(), 1);
    QCOMPARE(selectedResult.records.first().progress.attempts, static_cast<quint16>(1));

    game::AttemptHistoryStore reopenedHistory(historyPath, &key);
    QVector<game::CaseAttemptRecord> reopenedAttempts;
    QVERIFY2(reopenedHistory.load(&reopenedAttempts, &error), qPrintable(error));
    QCOMPARE(reopenedAttempts.size(), 1);
    QCOMPARE(reopenedAttempts.first().attemptNumber, static_cast<quint16>(1));
}

void GameDialogTest::progressSaveFailureDoesNotWriteHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    const QString historyPath = directory.filePath(QStringLiteral("case_attempts.json"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(), &error), qPrintable(error));

    const QByteArray key = testKey();
    GameDialog dialog(path, makeCase(), pickSequence({0, 1, 1, 1, 2, 0}), nullptr, historyPath, &key);
    const auto options = dialog.findChildren<QRadioButton *>();
    QPushButton *answer = nullptr;
    QPushButton *action = nullptr;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Ответить")) answer = button;
        if (button->text() == QStringLiteral("Далее") || button->text() == QStringLiteral("Показать итог")) action = button;
    }
    QVERIFY(answer && action);

    options.at(0)->setChecked(true); answer->click(); action->click();
    options.at(2)->setChecked(true); answer->click(); action->click();
    options.at(1)->setChecked(true); answer->click();

    // Break progress save by making cases.bin path unavailable for atomic replace.
    QVERIFY(QFile::remove(path));
    QVERIFY(QDir().mkpath(path)); // directory at cases.bin path prevents QSaveFile commit/open as intended

    action->click(); // Показать итог -> tries to save progress

    QVERIFY(!dialog.saved());
    QVERIFY(!QFile::exists(historyPath));

    QVector<game::CaseAttemptRecord> attempts;
    game::AttemptHistoryStore history(historyPath);
    QVERIFY2(history.load(&attempts, &error), qPrintable(error));
    QVERIFY(attempts.isEmpty());
}

void GameDialogTest::historyFailureAllowsRetryWithoutIncrementingAttempts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    const QString historyPath = directory.filePath(QStringLiteral("case_attempts.json"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(), &error), qPrintable(error));

    // Force history save failure: history path is a directory.
    QVERIFY(QDir().mkpath(historyPath));

    const QByteArray key = testKey();
    GameDialog dialog(path, makeCase(), pickSequence({0, 1, 1, 1, 2, 0}), nullptr, historyPath, &key);
    const auto options = dialog.findChildren<QRadioButton *>();
    QPushButton *answer = nullptr;
    QPushButton *action = nullptr;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Ответить")) answer = button;
        if (button->text() == QStringLiteral("Далее")
            || button->text() == QStringLiteral("Показать итог")
            || button->text() == QStringLiteral("Повторить сохранение")
            || button->text() == QStringLiteral("Повторить сохранение истории")) {
            action = button;
        }
    }
    QVERIFY(answer && action);

    options.at(0)->setChecked(true); answer->click(); action->click();
    options.at(2)->setChecked(true); answer->click(); action->click();
    options.at(1)->setChecked(true); answer->click();
    action->click(); // show summary: progress saved, history fails

    QVERIFY(dialog.saved()); // progress is saved
    game::CaseRecord saved;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &saved, &error), qPrintable(error));
    QCOMPARE(saved.progress.attempts, static_cast<quint16>(1));
    QCOMPARE(saved.progress.lastScore, static_cast<qint32>(2));

    // Refresh action pointer text may have changed.
    action = nullptr;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Повторить сохранение истории")) {
            action = button;
            break;
        }
    }
    QVERIFY(action);

    // Make history path writable and retry only history save.
    QVERIFY(QDir(historyPath).removeRecursively());
    action->click();

    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &saved, &error), qPrintable(error));
    QCOMPARE(saved.progress.attempts, static_cast<quint16>(1)); // not incremented again
    QCOMPARE(saved.progress.lastScore, static_cast<qint32>(2));

    QVERIFY2(QFile::exists(historyPath), "history file should exist after retry");
    game::AttemptHistoryStore history(historyPath, &key);
    QVector<game::CaseAttemptRecord> attempts;
    QVERIFY2(history.load(&attempts, &error), qPrintable(error));
    QCOMPARE(attempts.size(), 1);
    QCOMPARE(attempts.first().attemptNumber, static_cast<quint16>(1));
    QCOMPARE(attempts.first().scoreRaw, static_cast<qint32>(2));
    QCOMPARE(attempts.first().chosenOptions[0], static_cast<quint8>(2));
    QCOMPARE(attempts.first().chosenOptions[1], static_cast<quint8>(1));
    QCOMPARE(attempts.first().chosenOptions[2], static_cast<quint8>(0));
}


QTEST_MAIN(GameDialogTest)

#include "gamedialog_tests.moc"
