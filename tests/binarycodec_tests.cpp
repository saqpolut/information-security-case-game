#include "cases_source_fixture.h"
#include "core/models.h"
#include "core/validation.h"
#include "io/binarycodec.h"

#include <QDataStream>
#include <QIODevice>
#include <QtTest>

class BinaryCodecTest : public QObject
{
    Q_OBJECT

private slots:
    void sizes();
    void headerOffsets();
    void recordOffsets();
    void roundTripHeader();
    void roundTripRecord();
    void allSourceCasesRoundTrip();
    void sourceCasesPreserved();
    void headerErrors_data();
    void headerErrors();
    void oldVersionRejected();
    void recordErrors_data();
    void recordErrors();
    void overlongStringRejected();
    void fieldBoundaries_data();
    void fieldBoundaries();
    void utf8Boundaries();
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

game::CaseRecord makeCaseWithNegativeValues()
{
    game::CaseRecord record = makeValidCase();
    record.stages[0].options[0].points = 100;
    record.stages[0].options[2].points = -100;
    record.progress.attempts = 1;
    record.progress.lastScore = -8;
    record.progress.bestPercent = 0;
    record.progress.completed = 1;
    record.progress.chosenOptions = {0, 2, 0};
    return record;
}

bool setFieldValue(game::CaseRecord *record, const QString &field, const QString &value,
                   QString *error)
{
    if (field == QStringLiteral("title")) {
        record->title = value;
    } else if (field == QStringLiteral("theme")) {
        record->theme = value;
    } else if (field == QStringLiteral("situation")) {
        record->situation = value;
    } else if (field == QStringLiteral("stage.text")) {
        record->stages[0].text = value;
    } else if (field == QStringLiteral("option.text")) {
        record->stages[0].options[0].text = value;
    } else if (field == QStringLiteral("option.consequence")) {
        record->stages[0].options[0].consequence = value;
    } else if (field == QStringLiteral("option.explanation")) {
        record->stages[0].options[0].explanation = value;
    } else {
        if (error) {
            *error = QStringLiteral("unknown field");
        }
        return false;
    }
    return true;
}

QString fieldValue(const game::CaseRecord &record, const QString &field)
{
    if (field == QStringLiteral("title")) {
        return record.title;
    }
    if (field == QStringLiteral("theme")) {
        return record.theme;
    }
    if (field == QStringLiteral("situation")) {
        return record.situation;
    }
    if (field == QStringLiteral("stage.text")) {
        return record.stages[0].text;
    }
    if (field == QStringLiteral("option.text")) {
        return record.stages[0].options[0].text;
    }
    if (field == QStringLiteral("option.consequence")) {
        return record.stages[0].options[0].consequence;
    }
    if (field == QStringLiteral("option.explanation")) {
        return record.stages[0].options[0].explanation;
    }
    return {};
}

bool encodesFieldWithValue(const QString &field, const QString &value, QString *error)
{
    game::CaseRecord record = makeValidCase();
    if (!setFieldValue(&record, field, value, error)) {
        return false;
    }
    return !game::encodeRecord(record, error).isEmpty();
}

bool encodesFieldWithLength(const QString &field, int visibleBytes, QString *error)
{
    return encodesFieldWithValue(field, QString(visibleBytes, QLatin1Char('a')), error);
}

void addFieldBoundaryRows()
{
    QTest::addColumn<QString>("field");
    QTest::addColumn<int>("maxVisible");

    QTest::newRow("title") << QStringLiteral("title") << 63;
    QTest::newRow("theme") << QStringLiteral("theme") << 31;
    QTest::newRow("situation") << QStringLiteral("situation") << 1407;
    QTest::newRow("stage.text") << QStringLiteral("stage.text") << 447;
    QTest::newRow("option.text") << QStringLiteral("option.text") << 383;
    QTest::newRow("option.consequence") << QStringLiteral("option.consequence") << 319;
    QTest::newRow("option.explanation") << QStringLiteral("option.explanation") << 383;
}

} // namespace

void BinaryCodecTest::sizes()
{
    using namespace game::BinaryLayout;

    QCOMPARE(headerSize, 12);
    QCOMPARE(recordSize, 12680);
    QCOMPARE(contentSize, 12669);
    QCOMPARE(progressSize, 11);
    QCOMPARE(progressOffset, 12669);
    QCOMPARE(stageSize, 3718);
    QCOMPARE(optionSize, 1090);
    QCOMPARE(situationSize, 1408);
    QCOMPARE(stageTextSize, 448);
    QCOMPARE(optionTextSize, 384);
    QCOMPARE(consequenceSize, 320);
    QCOMPARE(explanationSize, 384);
    QCOMPARE(formatVersion, quint16(3));

    QCOMPARE(contentSize + progressSize, recordSize);
    QCOMPARE(firstStageOffset + 3 * stageSize, progressOffset);
    QCOMPARE(progressOffset + progressSize, recordSize);
    QCOMPARE(stageSize, stageTextSize + 3 * optionSize);
    QCOMPARE(optionSize, optionTextSize + 2 + consequenceSize + explanationSize);

    const game::FileHeader header{QStringLiteral("IBCS"), formatVersion, 0, 5};
    QCOMPARE(game::encodeHeader(header).size(), headerSize);
    QCOMPARE(game::encodeRecord(makeValidCase()).size(), recordSize);

    QCOMPARE(game::BinaryLayoutV2::recordSize, 6408);
    QCOMPARE(game::BinaryLayoutV2::formatVersion, quint16(2));
}

void BinaryCodecTest::headerOffsets()
{
    const game::FileHeader header{QStringLiteral("IBCS"), game::BinaryLayout::formatVersion,
                                  0, 0x01020304u};
    const QByteArray data = game::encodeHeader(header);

    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::signatureOffset + 0)), quint8('I'));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::signatureOffset + 1)), quint8('B'));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::signatureOffset + 2)), quint8('C'));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::signatureOffset + 3)), quint8('S'));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::versionOffset)), quint8(3));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::versionOffset + 1)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::reservedOffset)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::reservedOffset + 1)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::recordCountOffset + 0)), quint8(0x04));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::recordCountOffset + 1)), quint8(0x03));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::recordCountOffset + 2)), quint8(0x02));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::recordCountOffset + 3)), quint8(0x01));
}

void BinaryCodecTest::recordOffsets()
{
    const QByteArray data = game::encodeRecord(makeCaseWithNegativeValues());

    QCOMPARE(QByteArray::fromRawData(data.constData(), 8), QByteArray("CASE-005"));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::keyOffset + 8)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::difficultyOffset)), quint8(1));
    QCOMPARE(static_cast<quint8>(data.at(game::BinaryLayout::stageCountOffset)), quint8(3));

    const int stageZeroScoreOffset = game::BinaryLayout::firstStageOffset
                                     + game::BinaryLayout::stageTextSize
                                     + game::BinaryLayout::optionTextSize;
    QCOMPARE(static_cast<quint8>(data.at(stageZeroScoreOffset)), quint8(100));
    QCOMPARE(static_cast<quint8>(data.at(stageZeroScoreOffset + 1)), quint8(0));

    const int negativeScoreOffset = stageZeroScoreOffset + 2 * game::BinaryLayout::optionSize;
    QCOMPARE(static_cast<quint8>(data.at(negativeScoreOffset)), quint8(0x9C));
    QCOMPARE(static_cast<quint8>(data.at(negativeScoreOffset + 1)), quint8(0xFF));

    const int progress = game::BinaryLayout::progressOffset;
    QCOMPARE(static_cast<quint8>(data.at(progress + 0)), quint8(1));
    QCOMPARE(static_cast<quint8>(data.at(progress + 1)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(progress + 2)), quint8(0xF8));
    QCOMPARE(static_cast<quint8>(data.at(progress + 3)), quint8(0xFF));
    QCOMPARE(static_cast<quint8>(data.at(progress + 4)), quint8(0xFF));
    QCOMPARE(static_cast<quint8>(data.at(progress + 5)), quint8(0xFF));
    QCOMPARE(static_cast<quint8>(data.at(progress + 6)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(progress + 7)), quint8(1));
    QCOMPARE(static_cast<quint8>(data.at(progress + 8)), quint8(0));
    QCOMPARE(static_cast<quint8>(data.at(progress + 9)), quint8(2));
    QCOMPARE(static_cast<quint8>(data.at(progress + 10)), quint8(0));
}

void BinaryCodecTest::roundTripHeader()
{
    const game::FileHeader original{QStringLiteral("IBS2"), game::BinaryLayout::formatVersion,
                                    0, 7};
    const QByteArray bytes = game::encodeHeader(original);

    game::FileHeader decoded;
    QString error;
    QVERIFY2(game::decodeHeader(bytes, &decoded, &error), qPrintable(error));

    QCOMPARE(decoded.signature, original.signature);
    QCOMPARE(decoded.version, original.version);
    QCOMPARE(decoded.reserved, original.reserved);
    QCOMPARE(decoded.recordCount, original.recordCount);
    QCOMPARE(game::encodeHeader(decoded), bytes);
}

void BinaryCodecTest::roundTripRecord()
{
    const game::CaseRecord original = makeCaseWithNegativeValues();
    const QByteArray bytes = game::encodeRecord(original);

    game::CaseRecord decoded;
    QString error;
    QVERIFY2(game::decodeRecord(bytes, &decoded, &error), qPrintable(error));

    QCOMPARE(decoded.key, original.key);
    QCOMPARE(decoded.title, original.title);
    QCOMPARE(decoded.theme, original.theme);
    QCOMPARE(decoded.difficulty, original.difficulty);
    QCOMPARE(decoded.situation, original.situation);
    QCOMPARE(decoded.stageCount, original.stageCount);
    QCOMPARE(decoded.stages[0].options[0].points, original.stages[0].options[0].points);
    QCOMPARE(decoded.stages[0].options[2].points, original.stages[0].options[2].points);
    QCOMPARE(decoded.progress.lastScore, original.progress.lastScore);
    QCOMPARE(decoded.progress.chosenOptions, original.progress.chosenOptions);
    QCOMPARE(game::encodeRecord(decoded), bytes);
}

void BinaryCodecTest::allSourceCasesRoundTrip()
{
    QVector<game::CaseRecord> sourceCases;
    QString error;
    QVERIFY2(testfixture::loadSourceCases(&sourceCases, &error), qPrintable(error));
    QCOMPARE(sourceCases.size(), 5);

    QStringList keys;
    for (const game::CaseRecord &record : sourceCases) {
        keys.append(record.key);
    }
    const QStringList expectedKeys{QStringLiteral("CASE-001"), QStringLiteral("CASE-002"),
                                   QStringLiteral("CASE-003"), QStringLiteral("CASE-004"),
                                   QStringLiteral("CASE-005")};
    QCOMPARE(keys, expectedKeys);

    for (const game::CaseRecord &original : sourceCases) {
        const QByteArray bytes = game::encodeRecord(original, &error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        QCOMPARE(bytes.size(), game::BinaryLayout::recordSize);

        game::CaseRecord decoded;
        QVERIFY2(game::decodeRecord(bytes, &decoded, &error), qPrintable(error));

        QCOMPARE(decoded.key, original.key);
        QCOMPARE(decoded.title, original.title);
        QCOMPARE(decoded.theme, original.theme);
        QCOMPARE(decoded.difficulty, original.difficulty);
        QCOMPARE(decoded.situation, original.situation);
        QCOMPARE(decoded.stageCount, original.stageCount);

        for (int stage = 0; stage < 3; ++stage) {
            QCOMPARE(decoded.stages[stage].text, original.stages[stage].text);
            for (int option = 0; option < 3; ++option) {
                const game::Option &expected = original.stages[stage].options[option];
                const game::Option &actual = decoded.stages[stage].options[option];
                QCOMPARE(actual.text, expected.text);
                QCOMPARE(actual.points, expected.points);
                QCOMPARE(actual.consequence, expected.consequence);
                QCOMPARE(actual.explanation, expected.explanation);
            }
        }
        QCOMPARE(game::encodeRecord(decoded), bytes);
    }
}

void BinaryCodecTest::sourceCasesPreserved()
{
    QVector<game::CaseRecord> sourceCases;
    QString error;
    QVERIFY2(testfixture::loadSourceCases(&sourceCases, &error), qPrintable(error));

    // Key texts must load from the source file unchanged and stay within limits.
    QCOMPARE(sourceCases.at(0).key, QStringLiteral("CASE-001"));
    QCOMPARE(sourceCases.at(2).situation,
             QStringLiteral("После встречи в переговорной найден выключенный планшет компании. "
                            "Владелец и назначение устройства неизвестны."));
    QVERIFY(sourceCases.at(2).situation.toUtf8().size()
            <= game::FieldLimits::situationBytes - 1);

    QCOMPARE(sourceCases.at(0).stages[0].options[0].explanation,
             QStringLiteral("В том же чате отвечает тот же аккаунт; это не доказывает, что пишет Ирина."));
    QCOMPARE(sourceCases.at(2).stages[1].options[1].explanation,
             QStringLiteral("Внешний номер помогает IT найти устройство в учёте, а содержимое остаётся закрытым."));
    QCOMPARE(sourceCases.at(4).stages[2].options[1].explanation,
             QStringLiteral("Проверьте сообщение и путь, устраните причину, повторите сохранение и убедитесь, что файл открывается."));

    const int expectedMaximums[] = {42, 43, 37, 37, 8};
    for (int index = 0; index < sourceCases.size(); ++index) {
        const game::CaseRecord &record = sourceCases.at(index);
        int total = 0;
        for (int stage = 0; stage < 3; ++stage) {
            int stageMaximum = record.stages[stage].options[0].points;
            for (int option = 1; option < 3; ++option) {
                if (record.stages[stage].options[option].points > stageMaximum) {
                    stageMaximum = record.stages[stage].options[option].points;
                }
            }
            total += stageMaximum;
        }
        QCOMPARE(total, expectedMaximums[index]);
    }
}

void BinaryCodecTest::headerErrors_data()
{
    QTest::addColumn<QByteArray>("data");

    const game::FileHeader header{QStringLiteral("IBCS"), game::BinaryLayout::formatVersion, 0, 3};
    const QByteArray valid = game::encodeHeader(header);

    QByteArray badSignature = valid;
    badSignature[0] = 'X';
    QTest::newRow("bad-signature") << badSignature;

    QByteArray badVersion = valid;
    badVersion[game::BinaryLayout::versionOffset] = static_cast<char>(99);
    QTest::newRow("bad-version") << badVersion;

    QByteArray badReserved = valid;
    badReserved[game::BinaryLayout::reservedOffset] = 1;
    QTest::newRow("bad-reserved") << badReserved;

    QTest::newRow("truncated") << valid.left(11);

    QByteArray extra = valid;
    extra.append('\0');
    QTest::newRow("extra") << extra;
}

void BinaryCodecTest::headerErrors()
{
    QFETCH(QByteArray, data);

    game::FileHeader header;
    QString error;
    QVERIFY(!game::decodeHeader(data, &header, &error));
    QVERIFY(!error.isEmpty());
}

void BinaryCodecTest::oldVersionRejected()
{
    // v1 is rejected with an explicit migration message.
    QByteArray data = game::encodeHeader(
        game::FileHeader{QStringLiteral("IBCS"), game::BinaryLayout::formatVersion, 0, 1});
    QDataStream out(&data, QIODevice::ReadWrite);
    out.setByteOrder(QDataStream::LittleEndian);
    out.skipRawData(game::BinaryLayout::versionOffset);
    out << quint16(1);

    game::FileHeader header;
    QString error;
    QVERIFY(!game::decodeHeader(data, &header, &error));
    QVERIFY2(error.contains(QStringLiteral("версии 1")), qPrintable(error));

    // v2 is accepted for reading/migration.
    QByteArray v2 = game::encodeHeader(
        game::FileHeader{QStringLiteral("IBCS"), game::BinaryLayout::formatVersion, 0, 1});
    QDataStream out2(&v2, QIODevice::ReadWrite);
    out2.setByteOrder(QDataStream::LittleEndian);
    out2.skipRawData(game::BinaryLayout::versionOffset);
    out2 << quint16(2);
    error.clear();
    QVERIFY2(game::decodeHeader(v2, &header, &error), qPrintable(error));
    QCOMPARE(header.version, quint16(2));
}

void BinaryCodecTest::recordErrors_data()
{
    QTest::addColumn<QByteArray>("data");

    const QByteArray valid = game::encodeRecord(makeValidCase());

    QTest::newRow("truncated") << valid.left(game::BinaryLayout::recordSize - 1);
    QTest::newRow("v2-size-as-v3") << QByteArray(game::BinaryLayoutV2::recordSize, '\0');

    QByteArray extra = valid;
    extra.append('\0');
    QTest::newRow("extra") << extra;

    QByteArray invalidUtf8 = valid;
    invalidUtf8[game::BinaryLayout::titleOffset] = static_cast<char>(0xFF);
    QTest::newRow("invalid-utf8") << invalidUtf8;

    QByteArray controlCharacter = valid;
    controlCharacter[game::BinaryLayout::titleOffset] = '\n';
    QTest::newRow("control-character") << controlCharacter;

    QByteArray badPadding = valid;
    const int titleEnd = badPadding.indexOf('\0', game::BinaryLayout::titleOffset);
    QVERIFY(titleEnd >= 0);
    badPadding[titleEnd + 1] = 'X';
    QTest::newRow("bad-padding") << badPadding;

    QByteArray badKey = valid;
    badKey[game::BinaryLayout::keyOffset] = 'X';
    QTest::newRow("bad-key") << badKey;
}

void BinaryCodecTest::recordErrors()
{
    QFETCH(QByteArray, data);

    game::CaseRecord record;
    QString error;
    QVERIFY(!game::decodeRecord(data, &record, &error));
    QVERIFY(!error.isEmpty());
}

void BinaryCodecTest::overlongStringRejected()
{
    game::CaseRecord record = makeValidCase();
    record.title = QString(game::FieldLimits::titleBytes, QLatin1Char('a'));

    QString error;
    const QByteArray encoded = game::encodeRecord(record, &error);

    QVERIFY(encoded.isEmpty());
    QVERIFY(!error.isEmpty());
}

void BinaryCodecTest::fieldBoundaries_data()
{
    addFieldBoundaryRows();
}

void BinaryCodecTest::fieldBoundaries()
{
    QFETCH(QString, field);
    QFETCH(int, maxVisible);

    const QString value(maxVisible, QLatin1Char('a'));
    game::CaseRecord record = makeValidCase();
    QString error;
    QVERIFY2(setFieldValue(&record, field, value, &error), qPrintable(error));

    const QByteArray bytes = game::encodeRecord(record, &error);
    QVERIFY2(!bytes.isEmpty(), qPrintable(error));
    QCOMPARE(bytes.size(), game::BinaryLayout::recordSize);

    game::CaseRecord decoded;
    QVERIFY2(game::decodeRecord(bytes, &decoded, &error), qPrintable(error));
    QCOMPARE(fieldValue(decoded, field), value);

    error.clear();
    QVERIFY(!encodesFieldWithLength(field, maxVisible + 1, &error));
    QVERIFY(!error.isEmpty());
}

void BinaryCodecTest::utf8Boundaries()
{
    struct FieldCase {
        const char *field;
        int maxVisible;
    };
    // maxVisible = max UTF-8 bytes (field size - NUL). v3 doubled the case text fields.
    const FieldCase fields[] = {
        {"title", 63},
        {"theme", 31},
        {"situation", 1407},
        {"stage.text", 447},
        {"option.text", 383},
        {"option.consequence", 319},
        {"option.explanation", 383},
    };

    for (const FieldCase &item : fields) {
        const QString field = QString::fromLatin1(item.field);
        const QString fitting =
            QString((item.maxVisible - 1) / 2, QChar(0x0436)); // two UTF-8 bytes per char
        game::CaseRecord record = makeValidCase();
        QString error;
        QVERIFY2(setFieldValue(&record, field, fitting, &error), qPrintable(error));

        const QByteArray bytes = game::encodeRecord(record, &error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));

        game::CaseRecord decoded;
        QVERIFY2(game::decodeRecord(bytes, &decoded, &error), qPrintable(error));
        QCOMPARE(fieldValue(decoded, field), fitting);

        const QString overlong = QString((item.maxVisible + 1) / 2, QChar(0x0436));
        error.clear();
        QVERIFY2(!encodesFieldWithValue(field, overlong, &error), item.field);
        QVERIFY(!error.isEmpty());
    }
}

QTEST_GUILESS_MAIN(BinaryCodecTest)

#include "binarycodec_tests.moc"
