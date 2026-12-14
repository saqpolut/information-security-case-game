#include "core/models.h"
#include "core/validation.h"

#include <QtTest>

class ValidationTest : public QObject
{
    Q_OBJECT

private slots:
    void validCase();
    void keyNormalization_data();
    void keyNormalization();
    void invalidKeys_data();
    void invalidKeys();
    void textBoundaries_data();
    void textBoundaries();
    void numericBoundaries_data();
    void numericBoundaries();
    void scoreHelpers();
    void progress_data();
    void progress();
    void duplicates();
};

namespace {

game::CaseRecord makeValidCase()
{
    game::CaseRecord record;
    record.key = QStringLiteral("CASE-005");
    record.title = QStringLiteral("Контрольная запись");
    record.theme = QStringLiteral("контроль");
    record.difficulty = 1;
    record.situation = QStringLiteral("Перед сохранением учебного отчёта программа просит выбрать получателя, файл и действие после сохранения.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Получатель");
    record.stages[0].options[0] = {QStringLiteral("Оставить получателя, который подставлен автоматически"), 0,
                                   QStringLiteral("Получатель не проверен."),
                                   QStringLiteral("Автоматическое значение нужно сверить.")};
    record.stages[0].options[1] = {QStringLiteral("Сверить получателя с задачей"), 2,
                                   QStringLiteral("Получатель подтверждён."),
                                   QStringLiteral("Проверка перед отправкой снижает риск ошибки.")};
    record.stages[0].options[2] = {QStringLiteral("Удалить поле получателя"), -1,
                                   QStringLiteral("Отчёт сохранён без адресата."),
                                   QStringLiteral("Отсутствие поля не решает задачу.")};

    record.stages[1].text = QStringLiteral("Файл");
    record.stages[1].options[0] = {QStringLiteral("Выбрать первый файл по алфавиту"), 1,
                                   QStringLiteral("Файл выбран без полной проверки."),
                                   QStringLiteral("Алфавитный порядок не является критерием.")};
    record.stages[1].options[1] = {QStringLiteral("Сверить дату и автора файла"), 2,
                                   QStringLiteral("Выбран нужный файл."),
                                   QStringLiteral("Сверка признаков помогает выбрать версию.")};
    record.stages[1].options[2] = {QStringLiteral("Скопировать оба файла"), -1,
                                   QStringLiteral("Созданы лишние копии."),
                                   QStringLiteral("Лишние копии усложняют контроль.")};

    record.stages[2].text = QStringLiteral("Действие после сохранения");
    record.stages[2].options[0] = {QStringLiteral("Закрыть уведомление об ошибке"), 0,
                                   QStringLiteral("Ошибка не обработана."),
                                   QStringLiteral("Сообщение требует проверки.")};
    record.stages[2].options[1] = {QStringLiteral("Повторить сохранение после проверки"), 4,
                                   QStringLiteral("Сохранение завершено после устранения ошибки."),
                                   QStringLiteral("Действие выполнено после проверки.")};
    record.stages[2].options[2] = {QStringLiteral("Перезаписать файл без проверки"), -2,
                                   QStringLiteral("Риск повреждения результата сохранён."),
                                   QStringLiteral("Перезапись без проверки не устраняет причину.")};

    return record;
}

} // namespace

void ValidationTest::validCase()
{
    const game::ValidationResult result = game::validateCase(makeValidCase());
    if (!result.ok()) {
        qDebug().noquote() << result.firstMessage();
    }
    QVERIFY(result.ok());
}

void ValidationTest::keyNormalization_data()
{
    QTest::addColumn<QString>("raw");
    QTest::addColumn<QString>("expected");

    QTest::newRow("trim-and-lower") << QStringLiteral(" case-001 ") << QStringLiteral("CASE-001");
    QTest::newRow("already-normal") << QStringLiteral("CASE-005") << QStringLiteral("CASE-005");
    QTest::newRow("mixed-latin") << QStringLiteral("CaSe-123") << QStringLiteral("CASE-123");
}

void ValidationTest::keyNormalization()
{
    QFETCH(QString, raw);
    QFETCH(QString, expected);

    const QString normalized = game::normalizeKey(raw);
    QCOMPARE(normalized, expected);
    QVERIFY(game::isValidKeyFormat(normalized));
    QVERIFY(game::validateKey(raw).ok());
}

void ValidationTest::invalidKeys_data()
{
    QTest::addColumn<QString>("raw");

    QTest::newRow("short") << QStringLiteral("CASE-1");
    QTest::newRow("long") << QStringLiteral("CASE-0001");
    QTest::newRow("letters-in-number") << QStringLiteral("CASE-00A");
    QTest::newRow("tab") << QStringLiteral("CASE-12\t");
    QTest::newRow("no-prefix") << QStringLiteral("case_001");
}

void ValidationTest::invalidKeys()
{
    QFETCH(QString, raw);

    QVERIFY(!game::isValidKeyFormat(game::normalizeKey(raw)));
    QVERIFY(!game::validateKey(raw).ok());
}

void ValidationTest::textBoundaries_data()
{
    QTest::addColumn<QString>("value");
    QTest::addColumn<int>("maxBytes");
    QTest::addColumn<bool>("valid");

    QTest::newRow("ascii-limit") << QString(63, QLatin1Char('a')) << 63 << true;
    QTest::newRow("ascii-over") << QString(64, QLatin1Char('a')) << 63 << false;
    QTest::newRow("utf8-limit") << QString(15, QChar(0x430)) << 31 << true;
    QTest::newRow("utf8-over") << QString(16, QChar(0x430)) << 31 << false;
    // Doubled limits (v3): Russian text at exact byte boundary is valid; +1 Cyrillic char (+2 bytes) is over.
    // "limit + 1 byte" case uses valid UTF-8 (ASCII + Cyrillic mix) so rejection is by length, not by broken UTF-8.
    QTest::newRow("utf8-doubled-limit-cyrillic") << QString(223, QChar(0x430)) << 447 << true; // 223*2=446 bytes
    QTest::newRow("utf8-doubled-over-cyrillic") << QString(224, QChar(0x430)) << 447 << false; // 448 bytes
    QTest::newRow("utf8-limit-plus-one-byte-valid") << (QString(223, QChar(0x430)) + QLatin1Char('a')) << 447 << true; // 447 bytes, valid UTF-8
    QTest::newRow("utf8-limit-plus-two-bytes-over") << (QString(223, QChar(0x430)) + QStringLiteral("аб")) << 447 << false; // 450 bytes
    QTest::newRow("newline") << QStringLiteral("строка\nвторая") << 63 << false;
    QTest::newRow("tab") << QStringLiteral("строка\tвторая") << 63 << false;
    QTest::newRow("ordinary") << QStringLiteral("обычный текст") << 63 << true;
}

void ValidationTest::textBoundaries()
{
    QFETCH(QString, value);
    QFETCH(int, maxBytes);
    QFETCH(bool, valid);

    const game::ValidationResult r = game::validateText(value, maxBytes, QStringLiteral("situation"));
    QCOMPARE(r.ok(), valid);
    if (!valid) {
        // Error must name the field (human-readable), not be generic-only.
        QVERIFY(r.firstMessage().contains(QStringLiteral("Ситуация")));
        // For overlong text we require the length message; for control chars we require a clear field-named message.
        if (value.toUtf8().size() > maxBytes) {
            QVERIFY(r.firstMessage().contains(QStringLiteral("превышает допустимую длину")));
        }
    }
}

void ValidationTest::numericBoundaries_data()
{
    QTest::addColumn<quint8>("difficulty");
    QTest::addColumn<qint16>("points");
    QTest::addColumn<bool>("valid");

    QTest::newRow("min") << static_cast<quint8>(1) << static_cast<qint16>(-100) << true;
    QTest::newRow("max") << static_cast<quint8>(3) << static_cast<qint16>(100) << true;
    QTest::newRow("difficulty-low") << static_cast<quint8>(0) << static_cast<qint16>(-100) << false;
    QTest::newRow("difficulty-high") << static_cast<quint8>(4) << static_cast<qint16>(100) << false;
    QTest::newRow("points-low") << static_cast<quint8>(1) << static_cast<qint16>(-101) << false;
    QTest::newRow("points-high") << static_cast<quint8>(1) << static_cast<qint16>(101) << false;
}

void ValidationTest::numericBoundaries()
{
    QFETCH(quint8, difficulty);
    QFETCH(qint16, points);
    QFETCH(bool, valid);

    game::CaseRecord record = makeValidCase();
    record.difficulty = difficulty;
    record.stages[0].options[0].points = points;

    QCOMPARE(game::validateCase(record).ok(), valid);
}

void ValidationTest::scoreHelpers()
{
    game::CaseRecord record = makeValidCase();

    QCOMPARE(game::stageMaximum(record.stages[0]), qint64(2));
    QCOMPARE(game::caseMaximum(record), qint64(8));

    record.progress.chosenOptions = {0, 0, 0};
    QCOMPARE(game::rawScore(record), qint64(1));

    record.progress.chosenOptions = {1, 1, 1};
    QCOMPARE(game::rawScore(record), qint64(8));
}

void ValidationTest::progress_data()
{
    QTest::addColumn<quint16>("attempts");
    QTest::addColumn<qint32>("lastScore");
    QTest::addColumn<quint8>("bestPercent");
    QTest::addColumn<quint8>("completed");
    QTest::addColumn<quint8>("choice0");
    QTest::addColumn<quint8>("choice1");
    QTest::addColumn<quint8>("choice2");
    QTest::addColumn<bool>("valid");

    QTest::newRow("initial") << quint16(0) << qint32(0) << quint8(0) << quint8(0)
                             << quint8(0) << quint8(0) << quint8(0) << true;
    QTest::newRow("finished-zero-percent") << quint16(1) << qint32(-8) << quint8(0) << quint8(1)
                                           << quint8(0) << quint8(2) << quint8(0) << true;
    QTest::newRow("finished-max") << quint16(1) << qint32(42) << quint8(100) << quint8(1)
                                  << quint8(1) << quint8(1) << quint8(1) << true;
    QTest::newRow("not-completed") << quint16(1) << qint32(42) << quint8(50) << quint8(0)
                                   << quint8(1) << quint8(1) << quint8(1) << false;
    QTest::newRow("bad-choice") << quint16(1) << qint32(42) << quint8(50) << quint8(1)
                                << quint8(3) << quint8(1) << quint8(1) << false;
    QTest::newRow("initial-with-score") << quint16(0) << qint32(5) << quint8(0) << quint8(0)
                                        << quint8(0) << quint8(0) << quint8(0) << false;
    QTest::newRow("initial-completed") << quint16(0) << qint32(0) << quint8(0) << quint8(1)
                                       << quint8(0) << quint8(0) << quint8(0) << false;
    QTest::newRow("percent-over") << quint16(1) << qint32(42) << quint8(101) << quint8(1)
                                  << quint8(1) << quint8(1) << quint8(1) << false;
    QTest::newRow("initial-percent") << quint16(0) << qint32(0) << quint8(50) << quint8(0)
                                     << quint8(0) << quint8(0) << quint8(0) << false;
}

void ValidationTest::progress()
{
    QFETCH(quint16, attempts);
    QFETCH(qint32, lastScore);
    QFETCH(quint8, bestPercent);
    QFETCH(quint8, completed);
    QFETCH(quint8, choice0);
    QFETCH(quint8, choice1);
    QFETCH(quint8, choice2);
    QFETCH(bool, valid);

    game::Progress progress;
    progress.attempts = attempts;
    progress.lastScore = lastScore;
    progress.bestPercent = bestPercent;
    progress.completed = completed;
    progress.chosenOptions = {choice0, choice1, choice2};

    QCOMPARE(game::validateProgress(progress).ok(), valid);
}

void ValidationTest::duplicates()
{
    const QVector<QString> withDuplicate{QStringLiteral("CASE-001"),
                                         QStringLiteral(" case-001 "),
                                         QStringLiteral("CASE-002")};
    const QVector<QString> withoutDuplicate{QStringLiteral("CASE-001"),
                                            QStringLiteral("CASE-002")};

    QVERIFY(!game::validateNoDuplicateKeys(withDuplicate).ok());
    QVERIFY(game::validateNoDuplicateKeys(withoutDuplicate).ok());
}

QTEST_GUILESS_MAIN(ValidationTest)

#include "validation_tests.moc"
