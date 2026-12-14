#include "cases_source_fixture.h"
#include "security/dataprotection.h"
#include "io/binarycodec.h"
#include "storage/casestore.h"
#include "core/validation.h"

#include <QTemporaryDir>
#include <QtTest>

class CaseStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void initializeEmpty();
    void addAndFind();
    void updatePreservesProgressForMetadata();
    void updateResetsProgressForPoints();
    void updateAffectsOnlySelected();
    void removeSelected();
    void pagination();
    void allSourceCasesThroughStore();
    void invalidHeader();
    void corruptedFile();
    void errorLeavesOriginalUnchanged();
    void findByKeyExistingAndMissing();
    void sequentialFindStopsOnMatch();
    void rejectsOversizedFileBeforeRead();
    void addDuplicateLeavesOriginalUnchanged();
    void updateMissingAndDuplicateLeaveOriginalUnchanged();
    void updateProgressMissingAndDuplicateLeaveOriginalUnchanged();
    void removeMissingAndDuplicateLeaveOriginalUnchanged();
    void writeErrorLeavesOriginalUnchangedForCrud();
    void encryptedCrudAndFindRoundTrip();
    void encryptedWrongKeyAndTamperedTagFailWithoutPlaintext();
    void encryptedDuplicateMissingAndWriteErrorKeepOriginal();
    void migrateLegacyToEncryptedVerifiesHeaderAndData();
    void migrateLegacyRejectsWhenAlreadyEncryptedOrCorrupted();
};

namespace {

game::CaseRecord makeCase(const QString &key, const QString &title)
{
    game::CaseRecord record;
    record.key = key;
    record.title = title;
    record.theme = QStringLiteral("контроль");
    record.difficulty = 1;
    record.situation = QStringLiteral("Учебная ситуация для проверки хранилища.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Получатель");
    record.stages[0].options[0] = {QStringLiteral("Проверить получателя"), 2,
                                   QStringLiteral("Получатель подтверждён."),
                                   QStringLiteral("Проверка снижает риск ошибки.")};
    record.stages[0].options[1] = {QStringLiteral("Оставить без проверки"), 0,
                                   QStringLiteral("Получатель не проверен."),
                                   QStringLiteral("Значение нужно сверить.")};
    record.stages[0].options[2] = {QStringLiteral("Удалить поле"), -1,
                                   QStringLiteral("Поле удалено."),
                                   QStringLiteral("Удаление не решает задачу.")};

    record.stages[1].text = QStringLiteral("Файл");
    record.stages[1].options[0] = {QStringLiteral("Сверить дату"), 2,
                                   QStringLiteral("Выбран нужный файл."),
                                   QStringLiteral("Сверка помогает выбрать версию.")};
    record.stages[1].options[1] = {QStringLiteral("Взять первый по алфавиту"), 1,
                                   QStringLiteral("Файл выбран без проверки."),
                                   QStringLiteral("Алфавит не является критерием.")};
    record.stages[1].options[2] = {QStringLiteral("Скопировать оба"), -1,
                                   QStringLiteral("Созданы лишние копии."),
                                   QStringLiteral("Лишние копии мешают контролю.")};

    record.stages[2].text = QStringLiteral("Действие");
    record.stages[2].options[0] = {QStringLiteral("Повторить после проверки"), 4,
                                   QStringLiteral("Действие выполнено."),
                                   QStringLiteral("Проверка завершена.")};
    record.stages[2].options[1] = {QStringLiteral("Закрыть сообщение"), 0,
                                   QStringLiteral("Сообщение не обработано."),
                                   QStringLiteral("Сообщение требует проверки.")};
    record.stages[2].options[2] = {QStringLiteral("Перезаписать без проверки"), -2,
                                   QStringLiteral("Риск сохранён."),
                                   QStringLiteral("Причина не устранена.")};

    return record;
}

game::CaseRecord caseWithProgress()
{
    game::CaseRecord record = makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись"));
    record.progress.attempts = 3;
    record.progress.lastScore = 32;
    record.progress.bestPercent = 76;
    record.progress.completed = 1;
    record.progress.chosenOptions = {1, 1, 2};
    return record;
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

} // namespace

void CaseStoreTest::initializeEmpty()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY(store.exists());
    QCOMPARE(QFileInfo(path).size(), qint64(game::BinaryLayout::headerSize));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(0));
    QVERIFY2(store.validateStructure(&error), qPrintable(error));

    QVector<game::CaseRecord> page;
    QVERIFY2(store.listPage(0, game::CaseStore::defaultPageSize, &page, &error), qPrintable(error));
    QVERIFY(page.isEmpty());

    const QByteArray before = readFileBytes(path);
    QVERIFY(!store.initializeEmpty(&error));
    QCOMPARE(readFileBytes(path), before);
}

void CaseStoreTest::addAndFind()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись")), &error),
             qPrintable(error));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(1));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral(" case-005 "), &found, &error), qPrintable(error));
    QCOMPARE(found.key, QStringLiteral("CASE-005"));

    QVERIFY(!store.findByKey(QStringLiteral("CASE-00"), &found, &error));

    QVERIFY(!store.add(makeCase(QStringLiteral("case-005"), QStringLiteral("Дубликат")), &error));
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(1));
}

void CaseStoreTest::updatePreservesProgressForMetadata()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    const game::CaseRecord original = caseWithProgress();
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(original, &error), qPrintable(error));

    game::CaseRecord edited = original;
    edited.title = QStringLiteral("Новое название");
    edited.progress = game::Progress();
    QVERIFY2(store.update(edited, &error), qPrintable(error));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Новое название"));
    QCOMPARE(found.progress.attempts, original.progress.attempts);
    QCOMPARE(found.progress.lastScore, original.progress.lastScore);
    QCOMPARE(found.progress.bestPercent, original.progress.bestPercent);
    QCOMPARE(found.progress.completed, original.progress.completed);
    QCOMPARE(found.progress.chosenOptions, original.progress.chosenOptions);
}

void CaseStoreTest::updateResetsProgressForPoints()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    const game::CaseRecord original = caseWithProgress();
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(original, &error), qPrintable(error));

    game::CaseRecord edited = original;
    edited.stages[0].options[0].points = 3;
    QVERIFY2(store.update(edited, &error), qPrintable(error));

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

void CaseStoreTest::updateAffectsOnlySelected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Первая")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-900"), QStringLiteral("Вторая")), &error), qPrintable(error));

    const QByteArray secondBefore = recordBytesAt(path, 1);

    game::CaseRecord edited = makeCase(QStringLiteral("CASE-005"), QStringLiteral("Изменённая"));
    QVERIFY2(store.update(edited, &error), qPrintable(error));

    QCOMPARE(recordBytesAt(path, 1), secondBefore);

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Изменённая"));
}

void CaseStoreTest::removeSelected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Первая")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-900"), QStringLiteral("Вторая")), &error), qPrintable(error));

    QVERIFY2(store.remove(QStringLiteral("case-900")), qPrintable(error));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(1));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-005"), &found, &error), qPrintable(error));
    QVERIFY(!store.findByKey(QStringLiteral("CASE-900"), &found, &error));
}

void CaseStoreTest::pagination()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Первая")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-002"), QStringLiteral("Вторая")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-003"), QStringLiteral("Третья")), &error), qPrintable(error));

    QVector<game::CaseRecord> page;
    QVERIFY2(store.listPage(0, 2, &page, &error), qPrintable(error));
    QCOMPARE(page.size(), 2);
    QCOMPARE(page.at(0).key, QStringLiteral("CASE-001"));
    QCOMPARE(page.at(1).key, QStringLiteral("CASE-002"));

    QVERIFY2(store.listPage(1, 2, &page, &error), qPrintable(error));
    QCOMPARE(page.size(), 1);
    QCOMPARE(page.at(0).key, QStringLiteral("CASE-003"));

    QVERIFY2(store.listPage(2, 2, &page, &error), qPrintable(error));
    QVERIFY(page.isEmpty());
}

void CaseStoreTest::allSourceCasesThroughStore()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QVector<game::CaseRecord> sourceCases;
    QString error;
    QVERIFY2(testfixture::loadSourceCases(&sourceCases, &error), qPrintable(error));
    QCOMPARE(sourceCases.size(), 5);

    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    for (const game::CaseRecord &record : sourceCases) {
        QVERIFY2(store.add(record, &error), qPrintable(error));
    }

    QCOMPARE(QFileInfo(path).size(),
             qint64(game::BinaryLayout::headerSize
                    + sourceCases.size() * game::BinaryLayout::recordSize));

    quint32 count = 0;
    QVERIFY2(store.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(sourceCases.size()));

    QVector<game::CaseRecord> stored;
    QVERIFY2(store.listPage(0, sourceCases.size(), &stored, &error), qPrintable(error));
    QCOMPARE(stored.size(), sourceCases.size());

    for (int index = 0; index < sourceCases.size(); ++index) {
        const game::CaseRecord &expected = sourceCases.at(index);
        const game::CaseRecord &actual = stored.at(index);
        QCOMPARE(actual.key, expected.key);
        QCOMPARE(actual.title, expected.title);
        QCOMPARE(actual.theme, expected.theme);
        QCOMPARE(actual.difficulty, expected.difficulty);
        QCOMPARE(actual.situation, expected.situation);
        for (int stage = 0; stage < 3; ++stage) {
            QCOMPARE(actual.stages[stage].text, expected.stages[stage].text);
            for (int option = 0; option < 3; ++option) {
                QCOMPARE(actual.stages[stage].options[option].text,
                         expected.stages[stage].options[option].text);
                QCOMPARE(actual.stages[stage].options[option].points,
                         expected.stages[stage].options[option].points);
                QCOMPARE(actual.stages[stage].options[option].consequence,
                         expected.stages[stage].options[option].consequence);
                QCOMPARE(actual.stages[stage].options[option].explanation,
                         expected.stages[stage].options[option].explanation);
            }
        }
    }

    game::CaseStore reopened(path);
    for (const game::CaseRecord &expected : sourceCases) {
        game::CaseRecord actual;
        QVERIFY2(reopened.findByKey(expected.key, &actual, &error), qPrintable(error));
        QCOMPARE(actual.title, expected.title);
        QCOMPARE(actual.situation, expected.situation);
    }
}

void CaseStoreTest::invalidHeader()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const QByteArray valid = readFileBytes(path);

    QByteArray badSignature = valid;
    badSignature[0] = 'X';
    QVERIFY(writeFileBytes(path, badSignature));
    QVERIFY(!store.validateStructure(&error));
    QVERIFY(!store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись")), &error));
    QCOMPARE(readFileBytes(path), badSignature);

    QByteArray badVersion = valid;
    badVersion[game::BinaryLayout::versionOffset] =
        static_cast<char>(game::BinaryLayout::formatVersion + 1);
    QVERIFY(writeFileBytes(path, badVersion));
    QVERIFY(!store.validateStructure(&error));

    QByteArray oldVersion = valid;
    oldVersion[game::BinaryLayout::versionOffset] = 1;
    oldVersion[game::BinaryLayout::versionOffset + 1] = 0;
    QVERIFY(writeFileBytes(path, oldVersion));
    QVERIFY(!store.validateStructure(&error));
    QVERIFY(!store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись")), &error));
    QCOMPARE(readFileBytes(path), oldVersion);

    QByteArray badReserved = valid;
    badReserved[game::BinaryLayout::reservedOffset] = 1;
    QVERIFY(writeFileBytes(path, badReserved));
    QVERIFY(!store.validateStructure(&error));

    QVERIFY(writeFileBytes(path, valid.left(game::BinaryLayout::headerSize - 1)));
    QVERIFY(!store.validateStructure(&error));

    QByteArray extra = valid;
    extra.append('\0');
    QVERIFY(writeFileBytes(path, extra));
    QVERIFY(!store.validateStructure(&error));
}

void CaseStoreTest::corruptedFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись")), &error), qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    corrupted[game::BinaryLayout::headerSize + 8] = 'X';
    QVERIFY(writeFileBytes(path, corrupted));

    QVERIFY(!store.validateStructure(&error));
    QVERIFY(!store.remove(QStringLiteral("CASE-005"), &error));
    QCOMPARE(readFileBytes(path), corrupted);
}

void CaseStoreTest::errorLeavesOriginalUnchanged()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    // Real write path now creates a missing parent directory (new dirs get private perms on Linux).
    const QString missingDirectoryPath = directory.filePath(QStringLiteral("missing"));
    const QString missingPath = directory.filePath(QStringLiteral("missing/cases.bin"));
    game::CaseStore missingStore(missingPath);

    QString error;
    QVERIFY2(missingStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY(QFileInfo::exists(missingPath));
    QVERIFY(QFileInfo(missingDirectoryPath).isDir());

    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    const QByteArray before = readFileBytes(path);

    QVERIFY(!store.update(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контрольная запись")), &error));
    QVERIFY(!store.remove(QStringLiteral("CASE-005"), &error));
    QCOMPARE(readFileBytes(path), before);
}

void CaseStoreTest::findByKeyExistingAndMissing()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::CaseStore store(directory.filePath(QStringLiteral("cases.bin")));

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Первый")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-002"), QStringLiteral("Второй")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-003"), QStringLiteral("Третий")), &error), qPrintable(error));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("case-002"), &found, &error), qPrintable(error));
    QCOMPARE(found.key, QStringLiteral("CASE-002"));
    QCOMPARE(found.title, QStringLiteral("Второй"));

    game::CaseRecord missing;
    error.clear();
    QVERIFY(!store.findByKey(QStringLiteral("CASE-999"), &missing, &error));
    QVERIFY(error.contains(QStringLiteral("не найдена")));
}

void CaseStoreTest::sequentialFindStopsOnMatch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Первый")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-002"), QStringLiteral("Второй")), &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-003"), QStringLiteral("Третий")), &error), qPrintable(error));

    int visited = 0;
    QString matchedKey;
    const bool ok = store.forEachRecord([&](const game::CaseRecord &record, quint32) {
        ++visited;
        if (game::normalizeKey(record.key) == QStringLiteral("CASE-002")) {
            matchedKey = record.key;
            return false; // early stop
        }
        return true;
    }, &error);

    QVERIFY2(ok, qPrintable(error));
    QCOMPARE(matchedKey, QStringLiteral("CASE-002"));
    QCOMPARE(visited, 2); // CASE-001, CASE-002; CASE-003 must not be visited
}


void CaseStoreTest::rejectsOversizedFileBeforeRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    // Create file just over encrypted case-store limit.
    const qint64 limit = game::CaseStore::kMaxEncryptedFileBytes;
    QByteArray chunk(1024 * 1024, '\0');
    qint64 written = 0;
    while (written <= limit) {
        const qint64 toWrite = qMin<qint64>(chunk.size(), (limit + 1) - written);
        QCOMPARE(f.write(chunk.constData(), static_cast<int>(toWrite)), static_cast<int>(toWrite));
        written += toWrite;
    }
    f.close();
    QVERIFY(QFileInfo(path).size() > limit);

    game::CaseStore store(path);
    QString error;
    QVERIFY(!store.validateStructure(&error));
    QVERIFY(error.contains(QStringLiteral("превышает допустимый размер")));
}

static QByteArray readAllFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

static game::CaseRecord makeFullCase(const QString &key, const QString &title = QStringLiteral("Кейс"))
{
    game::CaseRecord record;
    record.key = key;
    record.title = title;
    record.theme = QStringLiteral("Тема");
    record.difficulty = 2;
    record.situation = QStringLiteral("Ситуация");
    record.stageCount = 3;
    for (int s = 0; s < 3; ++s) {
        record.stages[static_cast<size_t>(s)].text = QStringLiteral("Этап %1").arg(s + 1);
        for (int o = 0; o < 3; ++o) {
            auto &opt = record.stages[static_cast<size_t>(s)].options[static_cast<size_t>(o)];
            opt.text = QStringLiteral("Вариант %1").arg(o + 1);
            opt.points = static_cast<qint16>(o - 1);
            opt.consequence = QStringLiteral("Последствие");
            opt.explanation = QStringLiteral("Пояснение");
        }
    }
    return record;
}

void CaseStoreTest::addDuplicateLeavesOriginalUnchanged()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    QVERIFY(!store.add(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("Другое")), &error));
    QVERIFY(error.contains(QStringLiteral("дубликат")));
    QCOMPARE(readAllFile(path), before);
}

void CaseStoreTest::updateMissingAndDuplicateLeaveOriginalUnchanged()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-002")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    game::CaseRecord missing = makeFullCase(QStringLiteral("CASE-999"));
    QVERIFY(!store.update(missing, &error));
    QVERIFY(error.contains(QStringLiteral("не найдена")));
    QCOMPARE(readAllFile(path), before);

    // Duplicate key in file: craft by appending raw duplicate record.
    QTemporaryDir dir2;
    QVERIFY(dir2.isValid());
    const QString dupPath = dir2.filePath(QStringLiteral("dup.bin"));
    game::CaseStore dupStore(dupPath);
    QVERIFY2(dupStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(dupStore.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    // Append duplicate raw record manually to simulate corrupt/duplicate state.
    QFile f(dupPath);
    QVERIFY(f.open(QIODevice::ReadWrite));
    QByteArray all = f.readAll();
    const QByteArray rec = all.mid(game::BinaryLayout::headerSize, game::BinaryLayout::recordSize);
    QVERIFY(!rec.isEmpty());
    all.append(rec);
    // fix header count
    game::FileHeader h;
    QVERIFY(game::decodeHeader(all.left(game::BinaryLayout::headerSize), &h, &error));
    h.recordCount = 2;
    const QByteArray newHeader = game::encodeHeader(h, &error);
    all.replace(0, game::BinaryLayout::headerSize, newHeader);
    f.seek(0);
    f.resize(0);
    QVERIFY(f.write(all) == all.size());
    f.close();
    const QByteArray dupBefore = readAllFile(dupPath);
    QVERIFY(!dupStore.update(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("X")), &error));
    QVERIFY(error.contains(QStringLiteral("дубликат")));
    QCOMPARE(readAllFile(dupPath), dupBefore);
}

void CaseStoreTest::updateProgressMissingAndDuplicateLeaveOriginalUnchanged()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    game::Progress p;
    p.attempts = 1;
    p.lastScore = 1;
    p.bestPercent = 10;
    p.completed = 1;
    p.chosenOptions = {0, 1, 2};
    QVERIFY(!store.updateProgress(QStringLiteral("CASE-999"), p, &error));
    QVERIFY(error.contains(QStringLiteral("не найдена")));
    QCOMPARE(readAllFile(path), before);

    // duplicate case
    QTemporaryDir dir2;
    QVERIFY(dir2.isValid());
    const QString dupPath = dir2.filePath(QStringLiteral("dup.bin"));
    game::CaseStore dupStore(dupPath);
    QVERIFY2(dupStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(dupStore.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    QFile f(dupPath);
    QVERIFY(f.open(QIODevice::ReadWrite));
    QByteArray all = f.readAll();
    const QByteArray rec = all.mid(game::BinaryLayout::headerSize, game::BinaryLayout::recordSize);
    all.append(rec);
    game::FileHeader h;
    QVERIFY(game::decodeHeader(all.left(game::BinaryLayout::headerSize), &h, &error));
    h.recordCount = 2;
    all.replace(0, game::BinaryLayout::headerSize, game::encodeHeader(h, &error));
    f.seek(0); f.resize(0); QVERIFY(f.write(all) == all.size()); f.close();
    const QByteArray dupBefore = readAllFile(dupPath);
    QVERIFY(!dupStore.updateProgress(QStringLiteral("CASE-001"), p, &error));
    QVERIFY(error.contains(QStringLiteral("дубликат")));
    QCOMPARE(readAllFile(dupPath), dupBefore);
}

void CaseStoreTest::removeMissingAndDuplicateLeaveOriginalUnchanged()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    QVERIFY(!store.remove(QStringLiteral("CASE-999"), &error));
    QVERIFY(error.contains(QStringLiteral("не найдена")));
    QCOMPARE(readAllFile(path), before);

    QTemporaryDir dir2;
    QVERIFY(dir2.isValid());
    const QString dupPath = dir2.filePath(QStringLiteral("dup.bin"));
    game::CaseStore dupStore(dupPath);
    QVERIFY2(dupStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(dupStore.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    QFile f(dupPath);
    QVERIFY(f.open(QIODevice::ReadWrite));
    QByteArray all = f.readAll();
    const QByteArray rec = all.mid(game::BinaryLayout::headerSize, game::BinaryLayout::recordSize);
    all.append(rec);
    game::FileHeader h;
    QVERIFY(game::decodeHeader(all.left(game::BinaryLayout::headerSize), &h, &error));
    h.recordCount = 2;
    all.replace(0, game::BinaryLayout::headerSize, game::encodeHeader(h, &error));
    f.seek(0); f.resize(0); QVERIFY(f.write(all) == all.size()); f.close();
    const QByteArray dupBefore = readAllFile(dupPath);
    QVERIFY(!dupStore.remove(QStringLiteral("CASE-001"), &error));
    QVERIFY(error.contains(QStringLiteral("дубликат")));
    QCOMPARE(readAllFile(dupPath), dupBefore);
}

void CaseStoreTest::writeErrorLeavesOriginalUnchangedForCrud()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString blocked = dir.filePath(QStringLiteral("blocked.bin"));
    game::CaseStore store(blocked);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(blocked);

    // Replace file with directory so QSaveFile cannot open temp file.
    QVERIFY(QFile::remove(blocked));
    QVERIFY(QDir().mkpath(blocked));

    QVERIFY(!store.add(makeFullCase(QStringLiteral("CASE-002")), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo(blocked).isDir());

    // restore original file for other CRUD operations
    QDir(blocked).removeRecursively();
    QFile f(blocked);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QVERIFY(f.write(before) == before.size());
    f.close();

    QVERIFY(QFile::remove(blocked));
    QVERIFY(QDir().mkpath(blocked));
    QVERIFY(!store.update(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("New")), &error));
    QVERIFY(QFileInfo(blocked).isDir());

    QDir(blocked).removeRecursively();
    QVERIFY(f.open(QIODevice::WriteOnly));
    QVERIFY(f.write(before) == before.size());
    f.close();
    QVERIFY(QFile::remove(blocked));
    QVERIFY(QDir().mkpath(blocked));
    game::Progress p; p.attempts = 1; p.lastScore = 1; p.bestPercent = 10; p.completed = 1; p.chosenOptions = {0,1,2};
    QVERIFY(!store.updateProgress(QStringLiteral("CASE-001"), p, &error));
    QVERIFY(QFileInfo(blocked).isDir());

    QDir(blocked).removeRecursively();
    QVERIFY(f.open(QIODevice::WriteOnly));
    QVERIFY(f.write(before) == before.size());
    f.close();
    QVERIFY(QFile::remove(blocked));
    QVERIFY(QDir().mkpath(blocked));
    QVERIFY(!store.remove(QStringLiteral("CASE-001"), &error));
    QVERIFY(QFileInfo(blocked).isDir());
}

void CaseStoreTest::encryptedCrudAndFindRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    game::CaseStore store(path, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    const QByteArray initial = readAllFile(path);
    QVERIFY(game::DataProtection::isEncryptedContainer(initial));
    QVERIFY(!initial.contains("CASE-001"));
    QVERIFY(!initial.contains("Ситуация"));

    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("Первый")), &error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-002"), QStringLiteral("Второй")), &error), qPrintable(error));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("case-002"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Второй"));

    game::CaseRecord updated = makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("Обновлённый"));
    updated.progress.attempts = 9; // should be preserved/reset by normal rules
    QVERIFY2(store.update(updated, &error), qPrintable(error));
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Обновлённый"));

    game::Progress p;
    p.attempts = 2;
    p.lastScore = 5;
    p.bestPercent = 42;
    p.completed = 1;
    p.chosenOptions = {1, 0, 2};
    QVERIFY2(store.updateProgress(QStringLiteral("CASE-001"), p, &error), qPrintable(error));
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
    QCOMPARE(found.progress.attempts, static_cast<quint16>(2));
    QCOMPARE(found.progress.bestPercent, static_cast<quint8>(42));
    QCOMPARE(found.progress.chosenOptions[2], static_cast<quint8>(2));

    QVERIFY2(store.remove(QStringLiteral("CASE-002"), &error), qPrintable(error));
    QVERIFY(!store.findByKey(QStringLiteral("CASE-002"), &found, &error));

    const QByteArray finalBytes = readAllFile(path);
    QVERIFY(game::DataProtection::isEncryptedContainer(finalBytes));
    QVERIFY(!finalBytes.contains("Первый"));
    QVERIFY(!finalBytes.contains("Второй"));
    QVERIFY(!finalBytes.contains("Ситуация"));
    QVERIFY(!finalBytes.contains("Обновлённый"));
}

void CaseStoreTest::encryptedWrongKeyAndTamperedTagFailWithoutPlaintext()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");
    const QByteArray wrong = QByteArray("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    game::CaseStore store(path, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    game::CaseStore wrongStore(path, &wrong);
    game::CaseRecord found;
    QVERIFY(!wrongStore.findByKey(QStringLiteral("CASE-001"), &found, &error));
    QVERIFY(!wrongStore.update(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("X")), &error));
    QCOMPARE(readAllFile(path), before);

    QByteArray tampered = before;
    // Flip last byte (tag/ciphertext area) while keeping container structurally valid.
    tampered[tampered.size() - 1] = static_cast<char>(tampered.at(tampered.size() - 1) ^ 0xFF);
    const QString tamperedPath = dir.filePath(QStringLiteral("tampered.bin"));
    QVERIFY(writeFileBytes(tamperedPath, tampered));
    game::CaseStore tamperedStore(tamperedPath, &key);
    QVERIFY(!tamperedStore.findByKey(QStringLiteral("CASE-001"), &found, &error));
    QVERIFY(!tamperedStore.remove(QStringLiteral("CASE-001"), &error));
}

void CaseStoreTest::encryptedDuplicateMissingAndWriteErrorKeepOriginal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");
    game::CaseStore store(path, &key);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
    const QByteArray before = readAllFile(path);

    QVERIFY(!store.add(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("Dup")), &error));
    QVERIFY(error.contains(QStringLiteral("дубликат")));
    QCOMPARE(readAllFile(path), before);

    QVERIFY(!store.update(makeFullCase(QStringLiteral("CASE-999")), &error));
    QVERIFY(error.contains(QStringLiteral("не найдена")));
    QCOMPARE(readAllFile(path), before);

    game::Progress p; p.attempts = 1; p.lastScore = 1; p.bestPercent = 10; p.completed = 1; p.chosenOptions = {0,1,2};
    QVERIFY(!store.updateProgress(QStringLiteral("CASE-999"), p, &error));
    QCOMPARE(readAllFile(path), before);

    QVERIFY(!store.remove(QStringLiteral("CASE-999"), &error));
    QCOMPARE(readAllFile(path), before);

    // Write error: block target by replacing with directory.
    QVERIFY(QFile::remove(path));
    QVERIFY(QDir().mkpath(path));
    QVERIFY(!store.updateProgress(QStringLiteral("CASE-001"), p, &error));
    QVERIFY(QFileInfo(path).isDir());
}

void CaseStoreTest::migrateLegacyToEncryptedVerifiesHeaderAndData()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cases.bin"));

    // Create legacy plaintext store (no key).
    game::CaseStore plainStore(path);
    QString error;
    QVERIFY2(plainStore.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(plainStore.add(makeFullCase(QStringLiteral("CASE-001"), QStringLiteral("Секретный заголовок")), &error), qPrintable(error));

    const QByteArray before = readAllFile(path);
    QVERIFY(before.startsWith("IBCS"));
    QVERIFY(before.contains("Секретный заголовок")); // plaintext contains text

    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");
    game::CaseStore store(path, &key);
    QVERIFY2(store.migrateLegacyPlaintextToEncrypted(&error), qPrintable(error));

    const QByteArray after = readAllFile(path);
    QVERIFY(after.startsWith("IBENC1"));
    QVERIFY(!after.contains("Секретный заголовок"));
    QVERIFY(!after.contains("CASE-001"));
    QVERIFY(!after.contains("Ситуация"));

    game::CaseRecord found;
    QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
    QCOMPARE(found.title, QStringLiteral("Секретный заголовок"));
    QCOMPARE(found.key, QStringLiteral("CASE-001"));
    QCOMPARE(found.situation, makeFullCase(QStringLiteral("CASE-001")).situation);

    // Wrong key must fail.
    const QByteArray wrong = QByteArray("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    game::CaseStore wrongStore(path, &wrong);
    QVERIFY(!wrongStore.findByKey(QStringLiteral("CASE-001"), &found, &error));
}

namespace {

QByteArray encodeFixed(const QString &value, int size)
{
    QByteArray out(size, '\0');
    const QByteArray bytes = value.toUtf8();
    const int n = qMin(bytes.size(), size - 1);
    for (int i = 0; i < n; ++i) out[i] = bytes.at(i);
    return out;
}

void appendU16(QByteArray &out, quint16 v) { out.append(char(v & 0xff)); out.append(char((v >> 8) & 0xff)); }
void appendI16(QByteArray &out, qint16 v) { appendU16(out, static_cast<quint16>(v)); }
void appendU32(QByteArray &out, quint32 v) { out.append(char(v & 0xff)); out.append(char((v>>8)&0xff)); out.append(char((v>>16)&0xff)); out.append(char((v>>24)&0xff)); }
void appendI32(QByteArray &out, qint32 v) { appendU32(out, static_cast<quint32>(v)); }

QByteArray encodeRecordV2(const game::CaseRecord &record)
{
    QByteArray out;
    out.reserve(game::BinaryLayoutV2::recordSize);
    out += encodeFixed(game::normalizeKey(record.key), 9);
    out += encodeFixed(record.title, 64);
    out += encodeFixed(record.theme, 32);
    out.append(char(record.difficulty));
    out += encodeFixed(record.situation, 704);
    out.append(char(record.stageCount));
    for (int s = 0; s < 3; ++s) {
        const game::Stage &stage = record.stages[static_cast<quint8>(s)];
        out += encodeFixed(stage.text, 224);
        for (int o = 0; o < 3; ++o) {
            const game::Option &opt = stage.options[static_cast<quint8>(o)];
            out += encodeFixed(opt.text, 192);
            appendI16(out, opt.points);
            out += encodeFixed(opt.consequence, 160);
            out += encodeFixed(opt.explanation, 192);
        }
    }
    appendU16(out, record.progress.attempts);
    appendI32(out, record.progress.lastScore);
    out.append(char(record.progress.bestPercent));
    out.append(char(record.progress.completed));
    for (int i = 0; i < 3; ++i) out.append(char(record.progress.chosenOptions[static_cast<quint8>(i)]));
        if (out.size() != game::BinaryLayoutV2::recordSize) {
        out.clear();
    }
    return out;
}

QByteArray buildPlainV2(const QString &signature, const QVector<game::CaseRecord> &records)
{
    QByteArray out;
    out.reserve(game::BinaryLayoutV2::headerSize + records.size() * game::BinaryLayoutV2::recordSize);
    out += signature.toLatin1().leftJustified(4, '\0', true).left(4);
    appendU16(out, 2);
    appendU16(out, 0);
    appendU32(out, static_cast<quint32>(records.size()));
    for (const game::CaseRecord &r : records) out += encodeRecordV2(r);
    return out;
}

} // namespace

void CaseStoreTest::migrateLegacyRejectsWhenAlreadyEncryptedOrCorrupted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray key = QByteArray("0123456789abcdef0123456789abcdef");

    // Already encrypted: must be rejected and file unchanged.
    {
        const QString path = dir.filePath(QStringLiteral("encrypted.bin"));
        game::CaseStore store(path, &key);
        QString error;
        QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
        QVERIFY2(store.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));
        const QByteArray before = readAllFile(path);
        QVERIFY(before.startsWith("IBENC1"));

        QVERIFY(!store.migrateLegacyPlaintextToEncrypted(&error));
        QVERIFY(error.contains(QStringLiteral("уже зашифрован")));
        QCOMPARE(readAllFile(path), before);
    }

    // Corrupted legacy: must not be replaced.
    {
        const QString path = dir.filePath(QStringLiteral("broken.bin"));
        game::CaseStore plainStore(path);
        QString error;
        QVERIFY2(plainStore.initializeEmpty(&error), qPrintable(error));
        QVERIFY2(plainStore.add(makeFullCase(QStringLiteral("CASE-001")), &error), qPrintable(error));

        QByteArray broken = readAllFile(path);
        QVERIFY(broken.startsWith("IBCS"));
        broken.truncate(broken.size() - 10); // corrupt/truncate payload
        QVERIFY(writeFileBytes(path, broken));
        const QByteArray before = readAllFile(path);

        game::CaseStore store(path, &key);
        QVERIFY(!store.migrateLegacyPlaintextToEncrypted(&error));
        QCOMPARE(readAllFile(path), before); // original bytes unchanged
    }

    // Unknown format: rejected, not replaced.
    {
        const QString path = dir.filePath(QStringLiteral("unknown.bin"));
        const QByteArray before = QByteArray("NOT_A_CASE_FILE");
        QVERIFY(writeFileBytes(path, before));
        game::CaseStore store(path, &key);
        QString error;
        QVERIFY(!store.migrateLegacyPlaintextToEncrypted(&error));
        QCOMPARE(readAllFile(path), before);
    }

    // Plain v2 store is readable and can be migrated to encrypted current format; original unchanged on bad migration.
    {
        const QString path = dir.filePath(QStringLiteral("legacy_v2.bin"));
        const QByteArray plainV2 = buildPlainV2(QStringLiteral("IBCS"), {makeFullCase(QStringLiteral("CASE-001"))});
        QVERIFY(writeFileBytes(path, plainV2));
        const QByteArray before = readAllFile(path);

        game::CaseStore noKeyStore(path);
        game::CaseRecord found;
        QString error;
        QVERIFY2(noKeyStore.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
        QCOMPARE(found.title, QStringLiteral("Кейс"));

        game::CaseStore store(path, &key);
        QVERIFY2(store.migrateToCurrentFormat(&error), qPrintable(error)); // plaintext v2 -> plaintext v3
        const QByteArray migrated = readAllFile(path);
        QVERIFY(migrated.startsWith("IBCS"));
        // header version is 3
        QCOMPARE(static_cast<quint8>(migrated.at(4)), quint8(3));
        QCOMPARE(migrated.size(), game::BinaryLayout::headerSize + game::BinaryLayout::recordSize);
        QVERIFY2(store.findByKey(QStringLiteral("CASE-001"), &found, &error), qPrintable(error));
        QCOMPARE(found.title, QStringLiteral("Кейс"));
        QVERIFY(before != migrated);
    }

    // Encrypted v2 payload migrates to encrypted v3; corrupted encrypted source is not replaced.
    {
        const QString path = dir.filePath(QStringLiteral("legacy_v2_enc.bin"));
        const QByteArray plainV2 = buildPlainV2(QStringLiteral("IBCS"), {makeFullCase(QStringLiteral("CASE-002"))});
        QString error;
        const QByteArray encryptedV2 = game::DataProtection::encrypt(plainV2, key, QByteArray("IBCASE:legacy_v2_enc.bin"), &error);
        QVERIFY2(!encryptedV2.isEmpty(), qPrintable(error));
        QVERIFY(writeFileBytes(path, encryptedV2));
        const QByteArray before = readAllFile(path);

        game::CaseStore store(path, &key);
        game::CaseRecord found;
        QVERIFY2(store.findByKey(QStringLiteral("CASE-002"), &found, &error), qPrintable(error));
        QCOMPARE(found.key, QStringLiteral("CASE-002"));

        QVERIFY2(store.migrateToCurrentFormat(&error), qPrintable(error));
        const QByteArray after = readAllFile(path);
        QVERIFY(after.startsWith("IBENC1"));
        QVERIFY(after != before);
        QVERIFY2(store.findByKey(QStringLiteral("CASE-002"), &found, &error), qPrintable(error));

        // corrupted encrypted source: migration fails and bytes remain unchanged
        const QString badPath = dir.filePath(QStringLiteral("legacy_v2_enc_bad.bin"));
        QByteArray bad = encryptedV2;
        bad[bad.size() - 1] = static_cast<char>(bad[bad.size() - 1] ^ 0xFF);
        QVERIFY(writeFileBytes(badPath, bad));
        const QByteArray badBefore = readAllFile(badPath);
        game::CaseStore badStore(badPath, &key);
        QVERIFY(!badStore.migrateToCurrentFormat(&error));
        QCOMPARE(readAllFile(badPath), badBefore);
    }
}
QTEST_GUILESS_MAIN(CaseStoreTest)

#include "casestore_tests.moc"
