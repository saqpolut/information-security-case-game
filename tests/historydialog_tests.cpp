#include "storage/attempthistory.h"
#include "ui/historydialog.h"

#include <QDate>
#include <QDateTime>
#include <QLabel>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTime>
#include <QTimeZone>
#include <QTemporaryDir>
#include <QTest>

namespace {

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

QByteArray historyJson(const QString &savedAt)
{
    return QByteArray(
               "{\n"
               "  \"format\": \"IBAH\",\n"
               "  \"version\": 1,\n"
               "  \"attempts\": [\n"
               "    {\n"
               "      \"attemptId\": \"a1\",\n"
               "      \"savedAt\": \"" + savedAt.toUtf8() + "\",\n"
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
}

} // namespace

class HistoryDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void showsUtcZDateAndNoSnapshotNote();
    void showsLegacyDateWithoutAddingZ();
};

void HistoryDialogTest::showsUtcZDateAndNoSnapshotNote()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    QVERIFY(writeFile(path, historyJson(QStringLiteral("2024-01-15T10:30:00Z"))));

    HistoryDialog dialog(path);
    const auto labels = dialog.findChildren<QLabel *>();
    for (QLabel *label : labels) {
        QVERIFY(!label->text().contains(QStringLiteral("снимка попытки")));
        QVERIFY(!label->text().contains(QStringLiteral("не меняются при редактировании")));
    }

    auto *table = dialog.findChild<QTableWidget *>();
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->columnCount(), 6);
    QVERIFY(table->isColumnHidden(1));
    QCOMPARE(table->item(0, 0)->text(), QStringLiteral("2024-01-15T10:30:00Z"));
    QCOMPARE(table->item(0, 1)->text(), QStringLiteral("CASE-001")); // key kept internally
    QCOMPARE(table->item(0, 2)->text(), QStringLiteral("Название кейса"));

    // Details should not expose key, but should show title.
    table->selectRow(0);
    auto *details = dialog.findChild<QTextBrowser *>();
    QVERIFY(details);
    QVERIFY(!details->toPlainText().contains(QStringLiteral("CASE-001")));
    QVERIFY(details->toPlainText().contains(QStringLiteral("Название кейса")));
}

void HistoryDialogTest::showsLegacyDateWithoutAddingZ()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("case_attempts.json"));
    QVERIFY(writeFile(path, historyJson(QStringLiteral("2026-12-09T23:31:11"))));

    HistoryDialog dialog(path);
    auto *table = dialog.findChild<QTableWidget *>();
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 1);
    const QString shown = table->item(0, 0)->text();
    // Legacy date without timezone: if Asia/Novosibirsk timezone is available,
    // interpret it as local time and show converted UTC. If timezone data is not
    // available in the environment, do not guess or append "Z" automatically.
    const QTimeZone novosibirsk("Asia/Novosibirsk");
    if (novosibirsk.isValid()) {
        const QDateTime local(QDate(2026, 12, 9), QTime(23, 31, 11), novosibirsk);
        QVERIFY(local.isValid());
        QCOMPARE(shown, local.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'")));
        QVERIFY(!shown.contains(QStringLiteral("часового пояса")));
    } else {
        QCOMPARE(shown, QStringLiteral("2026-12-09T23:31:11 (часовой пояс не определён)"));
        QVERIFY(!shown.contains(QStringLiteral("Z")));
    }
    QVERIFY(!shown.contains(QStringLiteral("legacy")));

    // File must remain unchanged (no migration on read/open).
    const QByteArray raw = [&path]() {
        QFile file(path);
        file.open(QIODevice::ReadOnly);
        return file.readAll();
    }();
    QVERIFY(raw.contains("\"savedAt\": \"2026-12-09T23:31:11\""));
    QVERIFY(!raw.contains("\"savedAt\": \"2026-12-09T16:31:11Z\""));
}

QTEST_MAIN(HistoryDialogTest)

#include "historydialog_tests.moc"
