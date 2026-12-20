#include "analysis/attemptreport.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

namespace {

game::CaseAttemptRecord makeAttempt(const QString &id, const QString &savedAt,
                                    const QString &key, const QString &title,
                                    quint16 number, qint32 raw, qint64 maximum,
                                    int percent)
{
    game::CaseAttemptRecord attempt;
    attempt.attemptId = id;
    attempt.savedAtIso8601 = savedAt;
    attempt.caseKey = key;
    attempt.caseTitle = title;
    attempt.caseTheme = QStringLiteral("Тема");
    attempt.caseDifficulty = 2;
    attempt.attemptNumber = number;
    attempt.scoreRaw = raw;
    attempt.scoreMax = maximum;
    attempt.percent = percent;
    attempt.completed = true;
    return attempt;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return {};
    }
    return file.readAll();
}

}

class AttemptReportTest : public QObject
{
    Q_OBJECT

private slots:
    void buildsSummaryCasesAndDynamics();
    void escapesCsvAndUsesUtf8();
    void rendersTxtWithLimits();
    void writesReportAndReportsFailures();
    void exposesFileDialogStrings();
};

void AttemptReportTest::buildsSummaryCasesAndDynamics()
{
    QVector<game::CaseAttemptRecord> attempts;
    attempts.append(makeAttempt(QStringLiteral("a2"), QStringLiteral("2024-01-15T10:30:00Z"),
                                QStringLiteral("CASE-002"), QStringLiteral("Второй"), 1, 4, 10, 40));
    attempts.append(makeAttempt(QStringLiteral("a1"), QStringLiteral("2024-01-16T09:00:00Z"),
                                QStringLiteral("CASE-001"), QStringLiteral("Первый"), 1, 9, 10, 90));
    attempts.append(makeAttempt(QStringLiteral("a3"), QStringLiteral("2024-01-17T09:00:00Z"),
                                QStringLiteral("CASE-001"), QStringLiteral("Первый"), 2, 5, 10, 50));
    attempts.append(makeAttempt(QStringLiteral("a4"), QStringLiteral("2024-01-18T09:00:00Z"),
                                QStringLiteral("CASE-001"), QStringLiteral("Первый"), 3, 5, 10, 50));

    const game::AttemptReport report = game::buildAttemptReport(attempts);
    QCOMPARE(report.summary.attemptsCount, 4);
    QCOMPARE(report.summary.completedCount, 4);

    QCOMPARE(report.cases.size(), 2);
    QCOMPARE(report.cases.at(0).caseKey, QStringLiteral("CASE-001"));
    QCOMPARE(report.cases.at(0).attemptsCount, 3);
    QCOMPARE(report.cases.at(0).completedCount, 3);
    QCOMPARE(report.cases.at(0).bestPercent, 90);
    QCOMPARE(report.cases.at(0).bestScoreRaw, static_cast<qint32>(9));
    QCOMPARE(report.cases.at(0).firstSavedAt, QStringLiteral("2024-01-16T09:00:00Z"));
    QCOMPARE(report.cases.at(0).lastSavedAt, QStringLiteral("2024-01-18T09:00:00Z"));
    QCOMPARE(report.cases.at(0).lastPercent, 50);
}

void AttemptReportTest::escapesCsvAndUsesUtf8()
{
    QVector<game::CaseAttemptRecord> attempts;
    attempts.append(makeAttempt(QStringLiteral("a1"), QStringLiteral("2024-01-15T10:30:00Z"),
                                QStringLiteral("CASE-777"), QStringLiteral("Кейс, \"важный\"\nстрока"),
                                1, 7, 12, 58));

    const QByteArray data = game::renderAttemptReport(game::buildAttemptReport(attempts),
                                                       game::AttemptReportFormat::Csv);
    QVERIFY(data.startsWith(QByteArray::fromHex("efbbbf")));
    const QString csv = QString::fromUtf8(data.mid(3));
    QVERIFY(csv.contains(QStringLiteral("\"Кейс, \"\"важный\"\"\nстрока\"")));
    QVERIFY(!csv.contains(QStringLiteral("CASE-777")));
    QVERIFY(!csv.contains(QStringLiteral("Ключ")));
    QVERIFY(csv.contains(QStringLiteral("\r\n")));
}

void AttemptReportTest::rendersTxtWithLimits()
{
    QVector<game::CaseAttemptRecord> attempts;
    attempts.append(makeAttempt(QStringLiteral("a1"), QStringLiteral("2024-01-15T10:30:00Z"),
                                QStringLiteral("CASE-001"), QStringLiteral("Кейс «Особый»"),
                                1, 7, 12, 58));

    const QByteArray data = game::renderAttemptReport(game::buildAttemptReport(attempts),
                                                       game::AttemptReportFormat::Txt);
    QVERIFY(data.startsWith(QByteArray::fromHex("efbbbf")));
    const QString text = QString::fromUtf8(data.mid(3));
    QVERIFY(text.contains(QStringLiteral("Анализ прохождений")));
    QVERIFY(text.contains(QStringLiteral("Кейс «Особый»")));
    QVERIFY(!text.contains(QStringLiteral("CASE-001")));
    QVERIFY(!text.contains(QStringLiteral("Ключ")));
}

void AttemptReportTest::writesReportAndReportsFailures()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVector<game::CaseAttemptRecord> attempts;
    attempts.append(makeAttempt(QStringLiteral("a1"), QStringLiteral("2024-01-15T10:30:00Z"),
                                QStringLiteral("CASE-555"), QStringLiteral("Кейс"),
                                1, 7, 12, 58));
    const game::AttemptReport report = game::buildAttemptReport(attempts);
    const QString path = dir.filePath(QStringLiteral("report.csv"));
    QString error = QStringLiteral("ошибка");

    QVERIFY(game::writeAttemptReport(path, report, game::AttemptReportFormat::Csv, &error));
    QVERIFY(error.isEmpty());
    QCOMPARE(readFile(path), game::renderAttemptReport(report, game::AttemptReportFormat::Csv));
    QVERIFY(!QString::fromUtf8(readFile(path).mid(3)).contains(QStringLiteral("CASE-555")));

    const QString txtPath = dir.filePath(QStringLiteral("report.txt"));
    QVERIFY(game::writeAttemptReport(txtPath, report, game::AttemptReportFormat::Txt, &error));
    QVERIFY(!QString::fromUtf8(readFile(txtPath).mid(3)).contains(QStringLiteral("CASE-555")));

    const QString badPath = dir.filePath(QStringLiteral("missing/report.csv"));
    error.clear();
    QVERIFY(!game::writeAttemptReport(badPath, report, game::AttemptReportFormat::Csv, &error));
    QVERIFY(!error.isEmpty());
}

void AttemptReportTest::exposesFileDialogStrings()
{
    QCOMPARE(game::attemptReportFilter(game::AttemptReportFormat::Csv), QStringLiteral("CSV (*.csv)"));
    QCOMPARE(game::attemptReportFilter(game::AttemptReportFormat::Txt), QStringLiteral("Текст (*.txt)"));
    QCOMPARE(game::attemptReportDefaultFileName(game::AttemptReportFormat::Csv), QStringLiteral("analysis.csv"));
    QCOMPARE(game::attemptReportDefaultFileName(game::AttemptReportFormat::Txt), QStringLiteral("analysis.txt"));
}

QTEST_MAIN(AttemptReportTest)

#include "attemptreport_tests.moc"
