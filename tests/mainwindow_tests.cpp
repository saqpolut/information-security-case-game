#include "mainwindow.h"

#include "auth/authflow.h"
#include "storage/casestore.h"
#include "storage/selectedstore.h"
#include "ui/authdialog.h"

#include <QAction>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest>

namespace {

game::CaseRecord makeCase(int index)
{
    game::CaseRecord record;
    record.key = QStringLiteral("CASE-%1").arg(index, 3, 10, QLatin1Char('0'));
    record.title = QStringLiteral("Кейс %1").arg(index);
    record.theme = QStringLiteral("тема");
    record.difficulty = 1;
    record.situation = QStringLiteral("Ситуация.");
    record.stageCount = 3;
    for (int s = 0; s < 3; ++s) {
        record.stages[s].text = QStringLiteral("Этап %1").arg(s + 1);
        for (int o = 0; o < 3; ++o) {
            record.stages[s].options[o].text = QStringLiteral("Вариант %1").arg(o + 1);
            record.stages[s].options[o].points = (o == 1 ? 2 : (o == 0 ? 0 : -1));
            record.stages[s].options[o].consequence = QStringLiteral("Последствие");
            record.stages[s].options[o].explanation = QStringLiteral("Пояснение");
        }
    }
    return record;
}

QPushButton *findButton(QWidget *parent, const QString &text)
{
    for (QPushButton *button : parent->findChildren<QPushButton *>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

QLabel *findStatusLabel(QWidget *parent, const QString &needle)
{
    for (QLabel *label : parent->findChildren<QLabel *>()) {
        if (label->text().contains(needle)) {
            return label;
        }
    }
    return nullptr;
}

} // namespace

class MainWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void showsAllCasesWithoutPagination();
    void authDialogShowsProgramName();
    void exposesAnalysisMenuAction();
};

void MainWindowTest::showsAllCasesWithoutPagination()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));

    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    // More than old default page size (20) to ensure no pagination.
    for (int i = 1; i <= 25; ++i) {
        QVERIFY2(store.add(makeCase(i), &error), qPrintable(error));
    }

    MainWindow window(path);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Cases are loaded via menu action; trigger the same path as the UI button.
    const auto allButtons = window.findChildren<QPushButton *>();
    QPushButton *showList = nullptr;
    for (QPushButton *b : allButtons) {
        if (b->text() == QStringLiteral("Показать список")) showList = b;
    }
    QVERIFY(showList);
    showList->click();

    auto *table = window.findChild<QTableWidget *>();
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 25);

    // No pagination buttons.
    for (QPushButton *b : allButtons) {
        QVERIFY(b->text() != QStringLiteral("Назад"));
        QVERIFY(b->text() != QStringLiteral("Вперёд"));
        QVERIFY(!b->text().contains(QStringLiteral("Страница")));
    }

    // Status shows total count, no page number.
    const auto labels = window.findChildren<QLabel *>();
    bool foundStatus = false;
    for (QLabel *l : labels) {
        if (l->text().contains(QStringLiteral("Показано кейсов: 25"))) {
            foundStatus = true;
            QVERIFY(!l->text().contains(QStringLiteral("Страница")));
        }
    }
    QVERIFY2(foundStatus, "Status label with total count not found");
}

void MainWindowTest::authDialogShowsProgramName()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    game::AuthFlow flow(dir.filePath(QStringLiteral("credentials.bin")));
    QString error;
    QVERIFY2(flow.start(&error), qPrintable(error));

    AuthDialog dialog(&flow);
    QVERIFY(dialog.windowTitle().contains(QStringLiteral("Тренажёр по информационной безопасности")));
    bool found = false;
    for (QLabel *label : dialog.findChildren<QLabel *>()) {
        if (label->text().contains(QStringLiteral("Тренажёр по информационной безопасности"))) {
            found = true;
        }
    }
    QVERIFY(found);
}

void MainWindowTest::exposesAnalysisMenuAction()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    MainWindow window(path);
    QMenu *fileMenu = nullptr;
    for (QMenu *menu : window.findChildren<QMenu *>()) {
        if (menu->title() == QStringLiteral("Файл")) {
            fileMenu = menu;
        }
    }
    QVERIFY(fileMenu);

    bool found = false;
    for (QAction *action : fileMenu->actions()) {
        if (action->text() == QStringLiteral("Анализ прохождений")) {
            found = true;
        }
    }
    QVERIFY(found);
}

QTEST_MAIN(MainWindowTest)

#include "mainwindow_tests.moc"