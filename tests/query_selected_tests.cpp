#include "io/binarycodec.h"
#include "storage/casestore.h"
#include "storage/query.h"
#include "storage/selectedstore.h"

#include <QTemporaryDir>
#include <QtTest>

class QuerySelectedTest : public QObject
{
    Q_OBJECT

private slots:
    void emptyBase();
    void selectionConditionAndHeader();
    void existingSelectedPreservedOnError();
    void missingPrimaryRejected();
    void successfulRebuildReplacesOldSelected();
    void noMatchingCasesProducesEmptySelection();
    void viewSelectedFile();
    void filters();
    void sorting();
    void pagination();
    void selectedStoreRejectsOversizedFileBeforeRead();
};

namespace {

enum class ProgressKind {
    NotStarted,
    BelowThreshold,
    AtThreshold,
    AboveThreshold
};

game::CaseRecord makeCase(const QString &key, const QString &theme, quint8 difficulty,
                          ProgressKind progressKind)
{
    game::CaseRecord record;
    record.key = key;
    record.title = QStringLiteral("Учебный кейс");
    record.theme = theme;
    record.difficulty = difficulty;
    record.situation = QStringLiteral("Ситуация для проверки запросов.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Первый этап");
    record.stages[0].options[0] = {QStringLiteral("Верный вариант"), 2,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[0].options[1] = {QStringLiteral("Нейтральный вариант"), 0,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[0].options[2] = {QStringLiteral("Рискованный вариант"), -1,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};

    record.stages[1].text = QStringLiteral("Второй этап");
    record.stages[1].options[0] = {QStringLiteral("Верный вариант"), 2,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[1].options[1] = {QStringLiteral("Нейтральный вариант"), 1,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[1].options[2] = {QStringLiteral("Рискованный вариант"), -1,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};

    record.stages[2].text = QStringLiteral("Третий этап");
    record.stages[2].options[0] = {QStringLiteral("Верный вариант"), 4,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[2].options[1] = {QStringLiteral("Нейтральный вариант"), 0,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};
    record.stages[2].options[2] = {QStringLiteral("Рискованный вариант"), -2,
                                   QStringLiteral("Последствие."), QStringLiteral("Объяснение.")};

    switch (progressKind) {
    case ProgressKind::NotStarted:
        break;
    case ProgressKind::BelowThreshold:
        record.progress.attempts = 1;
        record.progress.lastScore = 20;
        record.progress.bestPercent = 30;
        record.progress.completed = 1;
        record.progress.chosenOptions = {0, 1, 2};
        break;
    case ProgressKind::AtThreshold:
        record.progress.attempts = 2;
        record.progress.lastScore = 40;
        record.progress.bestPercent = 60;
        record.progress.completed = 1;
        record.progress.chosenOptions = {0, 1, 2};
        break;
    case ProgressKind::AboveThreshold:
        record.progress.attempts = 1;
        record.progress.lastScore = 42;
        record.progress.bestPercent = 80;
        record.progress.completed = 1;
        record.progress.chosenOptions = {1, 0, 0};
        break;
    }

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

QVector<QString> collectKeys(const QString &path, const game::QuerySpec &spec,
                             bool *ok, QString *error)
{
    QVector<QString> keys;
    *ok = game::streamRecords(path, spec,
                              [&keys](const game::CaseRecord &record) {
                                  keys.append(record.key);
                                  return true;
                              },
                              error);
    return keys;
}

void addSampleRecords(game::CaseStore &store, QString *error)
{
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-900"), QStringLiteral("альфа"), 2,
                                ProgressKind::NotStarted), error), qPrintable(*error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-901"), QStringLiteral("бета"), 1,
                                ProgressKind::BelowThreshold), error), qPrintable(*error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-902"), QStringLiteral("альфа"), 2,
                                ProgressKind::AboveThreshold), error), qPrintable(*error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-903"), QStringLiteral("бета"), 3,
                                ProgressKind::AtThreshold), error), qPrintable(*error));
}

} // namespace

void QuerySelectedTest::emptyBase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    const QByteArray primaryBefore = readFileBytes(primaryPath);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));
    QCOMPARE(readFileBytes(primaryPath), primaryBefore);

    game::FileHeader header;
    game::CaseStore selectedStore(selectedPath);
    QVERIFY2(selectedStore.readHeader(&header, &error), qPrintable(error));
    QCOMPARE(header.signature, QStringLiteral("IBS2"));
    QCOMPARE(header.version, game::BinaryLayout::formatVersion);
    QCOMPARE(header.reserved, quint16(0));
    QCOMPARE(header.recordCount, quint32(0));
    QCOMPARE(QFileInfo(selectedPath).size(), qint64(game::BinaryLayout::headerSize));

    bool ok = false;
    const QVector<QString> keys = collectKeys(selectedPath, game::QuerySpec(), &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(keys.isEmpty());
}

void QuerySelectedTest::selectionConditionAndHeader()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(primary, &error);
    const QByteArray primaryBefore = readFileBytes(primaryPath);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));
    QCOMPARE(readFileBytes(primaryPath), primaryBefore);

    game::FileHeader header;
    game::CaseStore selectedStore(selectedPath);
    QVERIFY2(selectedStore.readHeader(&header, &error), qPrintable(error));
    QCOMPARE(header.signature, QStringLiteral("IBS2"));
    QCOMPARE(header.recordCount, quint32(2));
    QCOMPARE(QFileInfo(selectedPath).size(),
             qint64(game::BinaryLayout::headerSize + 2 * game::BinaryLayout::recordSize));

    bool ok = false;
    game::QuerySpec spec;
    const QVector<QString> keys = collectKeys(selectedPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    const QVector<QString> expected{QStringLiteral("CASE-900"), QStringLiteral("CASE-901")};
    QCOMPARE(keys, expected);
}

void QuerySelectedTest::existingSelectedPreservedOnError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(primary, &error);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));
    const QByteArray selectedBefore = readFileBytes(selectedPath);

    QByteArray corruptedPrimary = readFileBytes(primaryPath);
    corruptedPrimary[0] = 'X';
    QVERIFY(writeFileBytes(primaryPath, corruptedPrimary));

    QVERIFY(!selected.rebuild(&error));
    QCOMPARE(readFileBytes(selectedPath), selectedBefore);
}

void QuerySelectedTest::missingPrimaryRejected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));
    QVERIFY(!QFileInfo::exists(primaryPath));

    game::SelectedStore selected(primaryPath, selectedPath);
    QString error;
    QVERIFY(!selected.rebuild(&error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFileInfo::exists(selectedPath));
}

void QuerySelectedTest::successfulRebuildReplacesOldSelected()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(primary, &error);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));

    quint32 count = 0;
    QVERIFY2(selected.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(2));

    QVERIFY2(primary.remove(QStringLiteral("CASE-901"), &error), qPrintable(error));
    QVERIFY2(selected.rebuild(&error), qPrintable(error));

    QVERIFY2(selected.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(1));

    bool ok = false;
    const QVector<QString> keys = collectKeys(selectedPath, game::QuerySpec(), &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    const QVector<QString> expected{QStringLiteral("CASE-900")};
    QCOMPARE(keys, expected);
    QCOMPARE(QFileInfo(selectedPath).size(),
             qint64(game::BinaryLayout::headerSize + game::BinaryLayout::recordSize));
}

void QuerySelectedTest::noMatchingCasesProducesEmptySelection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(primary.add(makeCase(QStringLiteral("CASE-910"), QStringLiteral("альфа"), 1,
                                  ProgressKind::AtThreshold), &error), qPrintable(error));
    QVERIFY2(primary.add(makeCase(QStringLiteral("CASE-911"), QStringLiteral("бета"), 2,
                                  ProgressKind::AboveThreshold), &error), qPrintable(error));
    const QByteArray primaryBefore = readFileBytes(primaryPath);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));
    QCOMPARE(readFileBytes(primaryPath), primaryBefore);

    quint32 count = 99;
    QVERIFY2(selected.countRecords(&count, &error), qPrintable(error));
    QCOMPARE(count, quint32(0));
    QVERIFY2(selected.validateStructure(&error), qPrintable(error));

    bool ok = false;
    const QVector<QString> keys = collectKeys(selectedPath, game::QuerySpec(), &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(keys.isEmpty());
}

void QuerySelectedTest::viewSelectedFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    const QString selectedPath = directory.filePath(QStringLiteral("selected_cases.bin"));

    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(primary, &error);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY2(selected.rebuild(&error), qPrintable(error));

    game::QuerySpec spec;
    spec.pageNumber = 0;
    spec.pageSize = 20;

    bool ok = false;
    const QVector<QString> keys = collectKeys(selectedPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    const QVector<QString> expected{QStringLiteral("CASE-900"), QStringLiteral("CASE-901")};
    QCOMPARE(keys, expected);

    spec.pageNumber = 1;
    const QVector<QString> emptyPage = collectKeys(selectedPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(emptyPage.isEmpty());
}

void QuerySelectedTest::filters()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(primaryPath);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(store, &error);

    game::QuerySpec spec;

    spec.filter.theme = QStringLiteral("альфа");
    bool ok = false;
    QVector<QString> keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVector<QString> expected{QStringLiteral("CASE-900"), QStringLiteral("CASE-902")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.difficulty = 2;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-900"), QStringLiteral("CASE-902")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.status = game::CaseStatus::BelowThreshold;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-901")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.status = game::CaseStatus::NotStarted;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-900")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.status = game::CaseStatus::Passed;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-902"), QStringLiteral("CASE-903")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.theme = QStringLiteral("альфа");
    spec.filter.difficulty = 2;
    spec.filter.status = game::CaseStatus::Passed;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-902")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.filter.theme = QStringLiteral("альфа");
    spec.filter.difficulty = 3;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(keys.isEmpty());
}

void QuerySelectedTest::sorting()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(primaryPath);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(store, &error);

    bool ok = false;
    QVector<QString> keys;
    QVector<QString> expected;
    game::QuerySpec spec;

    spec = game::QuerySpec();
    spec.sortField = game::SortField::Theme;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-900"), QStringLiteral("CASE-902"),
                QStringLiteral("CASE-901"), QStringLiteral("CASE-903")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.sortField = game::SortField::Theme;
    spec.descending = true;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-901"), QStringLiteral("CASE-903"),
                QStringLiteral("CASE-900"), QStringLiteral("CASE-902")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.sortField = game::SortField::Difficulty;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-901"), QStringLiteral("CASE-900"),
                QStringLiteral("CASE-902"), QStringLiteral("CASE-903")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.sortField = game::SortField::Difficulty;
    spec.descending = true;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-903"), QStringLiteral("CASE-900"),
                QStringLiteral("CASE-902"), QStringLiteral("CASE-901")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.sortField = game::SortField::BestPercent;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-900"), QStringLiteral("CASE-901"),
                QStringLiteral("CASE-903"), QStringLiteral("CASE-902")};
    QCOMPARE(keys, expected);

    spec = game::QuerySpec();
    spec.sortField = game::SortField::BestPercent;
    spec.descending = true;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-902"), QStringLiteral("CASE-903"),
                QStringLiteral("CASE-901"), QStringLiteral("CASE-900")};
    QCOMPARE(keys, expected);
}

void QuerySelectedTest::pagination()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString primaryPath = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(primaryPath);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    addSampleRecords(store, &error);

    game::QuerySpec spec;
    spec.pageSize = 2;
    bool ok = false;

    spec.pageNumber = 0;
    QVector<QString> keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVector<QString> expected{QStringLiteral("CASE-900"), QStringLiteral("CASE-901")};
    QCOMPARE(keys, expected);

    spec.pageNumber = 1;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    expected = {QStringLiteral("CASE-902"), QStringLiteral("CASE-903")};
    QCOMPARE(keys, expected);

    spec.pageNumber = 2;
    keys = collectKeys(primaryPath, spec, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(keys.isEmpty());
}


void QuerySelectedTest::selectedStoreRejectsOversizedFileBeforeRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString primaryPath = dir.filePath(QStringLiteral("cases.bin"));
    game::CaseStore primary(primaryPath);
    QString error;
    QVERIFY2(primary.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(primary.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Тема"), 1, ProgressKind::NotStarted), &error), qPrintable(error));

    const QString selectedPath = dir.filePath(QStringLiteral("selected.bin"));
    QFile f(selectedPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    const qint64 limit = game::CaseStore::kMaxEncryptedFileBytes;
    QByteArray chunk(1024 * 1024, '\0');
    qint64 written = 0;
    while (written <= limit) {
        const qint64 toWrite = qMin<qint64>(chunk.size(), (limit + 1) - written);
        QCOMPARE(f.write(chunk.constData(), static_cast<int>(toWrite)), static_cast<int>(toWrite));
        written += toWrite;
    }
    f.close();
    QVERIFY(QFileInfo(selectedPath).size() > limit);

    game::SelectedStore selected(primaryPath, selectedPath);
    QVERIFY(!selected.validateStructure(&error));
    QVERIFY(error.contains(QStringLiteral("превышает допустимый размер")));
}
QTEST_GUILESS_MAIN(QuerySelectedTest)

#include "query_selected_tests.moc"
