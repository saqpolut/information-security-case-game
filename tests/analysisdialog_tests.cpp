#include "ui/analysisdialog.h"

#include <QAbstractItemView>
#include <QFile>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

namespace {

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)){
        return false;
    }
    if (file.write(data) != data.size()){
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

QByteArray historyJson()
{
    return QByteArray(
        "{\n"
        "  \"format\": \"IBAH\",\n"
        "  \"version\": 1,\n"
        "  \"attempts\": [\n"
        "    {\n"
        "      \"attemptId\": \"a2\",\n"
        "      \"savedAt\": \"2024-01-17T09:00:00Z\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Кейс, \\\"важный\\\"\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 2,\n"
        "      \"scoreRaw\": 5,\n"
        "      \"scoreMax\": 10,\n"
        "      \"percent\": 50,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [1,0,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B1\",\"points\":5,\"consequence\":\"CB1\",\"explanation\":\"EB1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A2\",\"points\":3,\"consequence\":\"CA2\",\"explanation\":\"EA2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    },\n"
        "    {\n"
        "      \"attemptId\": \"a1\",\n"
        "      \"savedAt\": \"2024-01-16T09:00:00Z\",\n"
        "      \"caseKey\": \"CASE-001\",\n"
        "      \"caseTitle\": \"Кейс, \\\"важный\\\"\",\n"
        "      \"caseTheme\": \"Тема\",\n"
        "      \"caseDifficulty\": 2,\n"
        "      \"attemptNumber\": 1,\n"
        "      \"scoreRaw\": 9,\n"
        "      \"scoreMax\": 10,\n"
        "      \"percent\": 90,\n"
        "      \"completed\": true,\n"
        "      \"chosenOptions\": [0,1,2],\n"
        "      \"selectedStages\": [\n"
        "        {\"stageIndex\":0,\"stageText\":\"Этап 1\",\"selectedOption\":{\"originalIndex\":0,\"text\":\"A1\",\"points\":5,\"consequence\":\"CA1\",\"explanation\":\"EA1\"}},\n"
        "        {\"stageIndex\":1,\"stageText\":\"Этап 2\",\"selectedOption\":{\"originalIndex\":1,\"text\":\"B2\",\"points\":3,\"consequence\":\"CB2\",\"explanation\":\"EB2\"}},\n"
        "        {\"stageIndex\":2,\"stageText\":\"Этап 3\",\"selectedOption\":{\"originalIndex\":2,\"text\":\"C3\",\"points\":-1,\"consequence\":\"CC3\",\"explanation\":\"EC3\"}}\n"
        "      ]\n"
        "    }\n"
        "  ]\n"
        "}\n");
}

QByteArray emptyHistoryJson()
{
    return QByteArray("{\"format\":\"IBAH\",\"version\":1,\"attempts\":[]}\n");
}

}

class AnalysisDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void showsSummaryCases();
    void disablesExportForMissingHistory();
    void disablesExportForEmptyHistory();
    void disablesExportForBrokenHistory();
};

void AnalysisDialogTest::showsSummaryCases()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    QVERIFY(writeFile(path, historyJson()));

    AnalysisDialog dialog(path);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Анализ прохождений"));
    QCOMPARE(dialog.report().summary.attemptsCount, 2);
    QCOMPARE(dialog.report().cases.size(), 1);
    QCOMPARE(dialog.report().cases.at(0).caseKey, QStringLiteral("CASE-001"));

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().isEmpty());

    auto assertNoVisibleKey = [](QTableWidget *table) {
        for (int column = 0; column < table->columnCount(); ++column) {
            if (table->isColumnHidden(column)) {
                continue;
            }
            QVERIFY(table->horizontalHeaderItem(column)->text() != QStringLiteral("Ключ"));
            for (int row = 0; row < table->rowCount(); ++row) {
                QTableWidgetItem *item = table->item(row, column);
                if (item) {
                    QVERIFY(!item->text().contains(QStringLiteral("CASE-001")));
                }
            }
        }
    };

    auto *cases = dialog.findChild<QTableWidget *>(QStringLiteral("casesTable"));
    QVERIFY(cases);
    QVERIFY(cases->isColumnHidden(0));
    QVERIFY(!cases->isColumnHidden(1));
    QCOMPARE(cases->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOn);
    QCOMPARE(cases->horizontalScrollMode(), QAbstractItemView::ScrollPerPixel);
    auto *casesHeader = cases->horizontalHeader();
    QVERIFY(casesHeader->minimumSectionSize() >= 100);
    QCOMPARE(casesHeader->sectionViewportPosition(0), 0);
    QCOMPARE(casesHeader->sectionViewportPosition(1), 0);
    int visibleWidth = 0;
    for (int column = 1; column < cases->columnCount(); ++column) {
        QCOMPARE(casesHeader->sectionResizeMode(column), QHeaderView::Interactive);
        const QString title = cases->horizontalHeaderItem(column)->text();
        QVERIFY2(casesHeader->sectionSize(column) >= casesHeader->fontMetrics().horizontalAdvance(title) + 20,
                 qPrintable(title));
        visibleWidth += casesHeader->sectionSize(column);
    }
    QVERIFY(visibleWidth > 1200);
    assertNoVisibleKey(cases);
    QCOMPARE(cases->rowCount(), 1);
    QCOMPARE(cases->item(0, 1)->text(), QStringLiteral("Кейс, \"важный\""));
    QCOMPARE(cases->item(0, 4)->text(), QStringLiteral("2"));
    QCOMPARE(cases->item(0, 7)->text(), QStringLiteral("90%"));
    QCOMPARE(cases->item(0, 9)->text(), QStringLiteral("50%"));

    auto *csvButton = dialog.findChild<QPushButton *>(QStringLiteral("exportCsvButton"));
    auto *txtButton = dialog.findChild<QPushButton *>(QStringLiteral("exportTxtButton"));
    QVERIFY(csvButton);
    QVERIFY(txtButton);
    QVERIFY(csvButton->isEnabled());
    QVERIFY(txtButton->isEnabled());
}

void AnalysisDialogTest::disablesExportForMissingHistory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AnalysisDialog dialog(dir.filePath(QStringLiteral("missing.json")));
    QCOMPARE(dialog.report().summary.attemptsCount, 0);
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("exportCsvButton"))->isEnabled());
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("exportTxtButton"))->isEnabled());
}

void AnalysisDialogTest::disablesExportForEmptyHistory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    QVERIFY(writeFile(path, emptyHistoryJson()));

    AnalysisDialog dialog(path);
    QCOMPARE(dialog.report().summary.attemptsCount, 0);
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(status->text().contains(QStringLiteral("пуста")));
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("exportCsvButton"))->isEnabled());
}

void AnalysisDialogTest::disablesExportForBrokenHistory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    QVERIFY(writeFile(path, QByteArray("{not json")));

    AnalysisDialog dialog(path);
    QCOMPARE(dialog.report().summary.attemptsCount, 0);
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(status->text().contains(QStringLiteral("Не удалось загрузить")));
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("exportTxtButton"))->isEnabled());
}

QTEST_MAIN(AnalysisDialogTest)

#include "analysisdialog_tests.moc"
