#include "storage/casestore.h"
#include "ui/caseview.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class CaseViewTest : public QObject
{
    Q_OBJECT

private slots:
    void missingFileShowsError();
    void listPageShowsRows();
    void queryAppliesFiltersAndSorting();
    void titleFilterFindsBySubstringCaseInsensitive();
    void searchByKey();
    void invalidOrCorruptFile();
    void distinctThemesForAutocomplete();
};

namespace {

game::CaseRecord makeCase(const QString &key, const QString &title)
{
    game::CaseRecord record;
    record.key = key;
    record.title = title;
    record.theme = QStringLiteral("учебная тема");
    record.difficulty = 2;
    record.situation = QStringLiteral("Ситуация для проверки просмотра.");
    record.stageCount = 3;

    record.stages[0].text = QStringLiteral("Этап 1");
    record.stages[0].options[0] = {QStringLiteral("A"), 2, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[0].options[1] = {QStringLiteral("B"), 0, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[0].options[2] = {QStringLiteral("D"), -1, QStringLiteral("C"), QStringLiteral("E")};

    record.stages[1].text = QStringLiteral("Этап 2");
    record.stages[1].options[0] = {QStringLiteral("A"), 2, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[1].options[1] = {QStringLiteral("B"), 1, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[1].options[2] = {QStringLiteral("D"), -1, QStringLiteral("C"), QStringLiteral("E")};

    record.stages[2].text = QStringLiteral("Этап 3");
    record.stages[2].options[0] = {QStringLiteral("A"), 4, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[2].options[1] = {QStringLiteral("B"), 0, QStringLiteral("C"), QStringLiteral("E")};
    record.stages[2].options[2] = {QStringLiteral("D"), -2, QStringLiteral("C"), QStringLiteral("E")};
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

} // namespace

void CaseViewTest::missingFileShowsError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));

    game::CaseView view(path);
    const game::CaseRequestResult page = view.listPage(0);
    QCOMPARE(page.status, game::CaseRequestStatus::Error);
    QVERIFY(page.records.isEmpty());
    QVERIFY(!page.message.isEmpty());
    QVERIFY(!QFileInfo::exists(path));

    const game::CaseRequestResult search = view.find(QStringLiteral("CASE-005"));
    QCOMPARE(search.status, game::CaseRequestStatus::Error);
    QVERIFY(!QFileInfo::exists(path));

    const game::CaseRequestResult query = view.query(game::QuerySpec());
    QCOMPARE(query.status, game::CaseRequestStatus::Error);
    QVERIFY(query.records.isEmpty());
    QVERIFY(!query.message.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void CaseViewTest::listPageShowsRows()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Первый")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-002"), QStringLiteral("Второй")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-003"), QStringLiteral("Третий")), &error),
             qPrintable(error));

    const QByteArray before = readFileBytes(path);
    game::CaseView view(path);

    const game::CaseRequestResult page0 = view.listPage(0, 2);
    QCOMPARE(page0.status, game::CaseRequestStatus::Ok);
    QCOMPARE(page0.records.size(), 2);
    QCOMPARE(game::CaseView::row(page0.records.at(0)).at(0), QStringLiteral("CASE-001"));
    QCOMPARE(game::CaseView::row(page0.records.at(0)).at(1), QStringLiteral("Первый"));
    QCOMPARE(game::CaseView::row(page0.records.at(0)).at(2), QStringLiteral("учебная тема"));
    QCOMPARE(game::CaseView::row(page0.records.at(0)).at(3), QStringLiteral("2"));
    QCOMPARE(game::CaseView::row(page0.records.at(0)).at(4),
             QStringLiteral("Попытки: 0\n"
                            "Последний счёт: 0\n"
                            "Лучший процент: 0%\n"
                            "Завершён: нет"));

    const game::CaseRequestResult page1 = view.listPage(1, 2);
    QCOMPARE(page1.status, game::CaseRequestStatus::Ok);
    QCOMPARE(page1.records.size(), 1);
    QCOMPARE(page1.records.at(0).key, QStringLiteral("CASE-003"));

    QCOMPARE(readFileBytes(path), before);
}

void CaseViewTest::queryAppliesFiltersAndSorting()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    auto makePassedCase = [](const QString &key, const QString &title, const QString &theme,
                             quint8 difficulty, quint8 bestPercent) {
        game::CaseRecord record = makeCase(key, title);
        record.theme = theme;
        record.difficulty = difficulty;
        record.progress.attempts = 1;
        record.progress.lastScore = bestPercent;
        record.progress.bestPercent = bestPercent;
        record.progress.completed = 1;
        record.progress.chosenOptions = {0, 1, 2};
        return record;
    };

    QVERIFY2(store.add(makePassedCase(QStringLiteral("CASE-001"), QStringLiteral("Первый"),
                                      QStringLiteral("альфа"), 2, 80), &error),
             qPrintable(error));
    QVERIFY2(store.add(makePassedCase(QStringLiteral("CASE-002"), QStringLiteral("Второй"),
                                      QStringLiteral("альфа"), 2, 60), &error),
             qPrintable(error));
    QVERIFY2(store.add(makePassedCase(QStringLiteral("CASE-003"), QStringLiteral("Третий"),
                                      QStringLiteral("альфа"), 1, 90), &error),
             qPrintable(error));
    QVERIFY2(store.add(makePassedCase(QStringLiteral("CASE-004"), QStringLiteral("Четвёртый"),
                                      QStringLiteral("бета"), 2, 95), &error),
             qPrintable(error));

    game::CaseView view(path);
    game::QuerySpec spec;
    spec.filter.theme = QStringLiteral("альфа");
    spec.filter.difficulty = 2;
    spec.filter.status = game::CaseStatus::Passed;
    spec.sortField = game::SortField::BestPercent;
    spec.descending = true;
    spec.pageSize = 20;

    game::CaseRequestResult result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QCOMPARE(result.records.size(), 2);
    QCOMPARE(result.records.at(0).key, QStringLiteral("CASE-001"));
    QCOMPARE(result.records.at(1).key, QStringLiteral("CASE-002"));
    QCOMPARE(game::CaseView::row(result.records.at(0)).at(4),
             QStringLiteral("Попытки: 1\n"
                            "Последний счёт: 80\n"
                            "Лучший процент: 80%\n"
                            "Завершён: да"));

    spec.pageSize = 1;
    spec.pageNumber = 0;
    result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QCOMPARE(result.records.size(), 1);
    QCOMPARE(result.records.at(0).key, QStringLiteral("CASE-001"));

    spec.pageNumber = 1;
    result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QCOMPARE(result.records.size(), 1);
    QCOMPARE(result.records.at(0).key, QStringLiteral("CASE-002"));

    spec.pageNumber = 2;
    result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QVERIFY(result.records.isEmpty());

    spec = game::QuerySpec();
    spec.filter.theme = QStringLiteral("нет такой темы");
    result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QVERIFY(result.records.isEmpty());
}

void CaseViewTest::titleFilterFindsBySubstringCaseInsensitive()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);
    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-001"), QStringLiteral("Фишинг в почте")) , &error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-002"), QStringLiteral("Утечка пароля")) , &error), qPrintable(error));

    game::CaseView view(path);
    game::QuerySpec spec;
    spec.filter.title = QStringLiteral("фишинг");
    const game::CaseRequestResult result = view.query(spec);
    QCOMPARE(result.status, game::CaseRequestStatus::Ok);
    QCOMPARE(result.records.size(), 1);
    QCOMPARE(result.records.at(0).key, QStringLiteral("CASE-001"));
}

void CaseViewTest::searchByKey()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контроль")), &error),
             qPrintable(error));

    game::CaseView view(path);
    const game::CaseRequestResult found = view.find(QStringLiteral(" case-005 "));
    QCOMPARE(found.status, game::CaseRequestStatus::Ok);
    QCOMPARE(found.records.size(), 1);
    QCOMPARE(found.records.at(0).key, QStringLiteral("CASE-005"));

    const game::CaseRequestResult missing = view.find(QStringLiteral("CASE-999"));
    QCOMPARE(missing.status, game::CaseRequestStatus::NotFound);
    QVERIFY(missing.records.isEmpty());
    QCOMPARE(missing.message, QStringLiteral("Кейс не найден."));

    const game::CaseRequestResult bad = view.find(QStringLiteral("abc"));
    QCOMPARE(bad.status, game::CaseRequestStatus::NotFound);
}

void CaseViewTest::invalidOrCorruptFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));
    QVERIFY2(store.add(makeCase(QStringLiteral("CASE-005"), QStringLiteral("Контроль")), &error),
             qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    corrupted[0] = 'X';
    QVERIFY(writeFileBytes(path, corrupted));

    game::CaseView view(path);
    const game::CaseRequestResult page = view.listPage(0);
    QCOMPARE(page.status, game::CaseRequestStatus::Error);
    QVERIFY(!page.message.isEmpty());

    const game::CaseRequestResult search = view.find(QStringLiteral("CASE-005"));
    QCOMPARE(search.status, game::CaseRequestStatus::Error);

    const game::CaseRequestResult query = view.query(game::QuerySpec());
    QCOMPARE(query.status, game::CaseRequestStatus::Error);
    QVERIFY(!query.message.isEmpty());

    QCOMPARE(readFileBytes(path), corrupted);
}

void CaseViewTest::distinctThemesForAutocomplete()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("cases.bin"));
    game::CaseStore store(path);

    QString error;
    QVERIFY2(store.initializeEmpty(&error), qPrintable(error));

    auto makeThemedCase = [](const QString &key, const QString &theme) {
        game::CaseRecord record = makeCase(key, QStringLiteral("Название"));
        record.theme = theme;
        return record;
    };

    QVERIFY2(store.add(makeThemedCase(QStringLiteral("CASE-001"),
                                      QStringLiteral("поставщик")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeThemedCase(QStringLiteral("CASE-002"),
                                      QStringLiteral("Пароль")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeThemedCase(QStringLiteral("CASE-003"),
                                      QStringLiteral("ПОСТАВЩИК")), &error),
             qPrintable(error));
    QVERIFY2(store.add(makeThemedCase(QStringLiteral("CASE-004"),
                                      QStringLiteral(" почта ")), &error),
             qPrintable(error));

    const QByteArray before = readFileBytes(path);
    game::CaseView view(path);

    QString themesError;
    const QStringList themes = view.distinctThemes(&themesError);
    QVERIFY2(themesError.isEmpty(), qPrintable(themesError));
    QCOMPARE(themes.size(), 3);
    QCOMPARE(themes.at(0), QStringLiteral("Пароль"));
    QCOMPARE(themes.at(1), QStringLiteral("поставщик"));
    QCOMPARE(themes.at(2), QStringLiteral("почта"));

    game::CaseView missing(directory.filePath(QStringLiteral("missing.bin")));
    themesError = QStringLiteral("stale");
    QVERIFY(missing.distinctThemes(&themesError).isEmpty());
    QVERIFY(themesError.isEmpty());

    QCOMPARE(readFileBytes(path), before);
}

QTEST_GUILESS_MAIN(CaseViewTest)

#include "caseview_tests.moc"
