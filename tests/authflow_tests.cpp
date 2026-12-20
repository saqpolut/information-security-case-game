#include "auth/authflow.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class AuthFlowTest : public QObject
{
    Q_OBJECT

private slots:
    void firstRunStartsSetup();
    void mismatchDoesNotCreateFile();
    void cancelDoesNotCreateFile();
    void setupThenLogin();
    void wrongPasswordDoesNotOpenMenu();
    void setupErrorAllowsRetry();
    void readKeyMaterialErrorDuringLoginSetsError();
    void corruptFileDeniesAccess();
};

namespace {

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

void AuthFlowTest::firstRunStartsSetup()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    game::AuthFlow flow(directory.filePath(QStringLiteral("credentials.bin")));

    QString error;
    QVERIFY2(flow.start(&error), qPrintable(error));
    QCOMPARE(flow.stage(), game::AuthStage::Setup);
    QVERIFY(!flow.credentials().exists());
}

void AuthFlowTest::mismatchDoesNotCreateFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::AuthFlow flow(path);

    QString error;
    QVERIFY2(flow.start(&error), qPrintable(error));

    const QString password = QStringLiteral("Секрет123");
    const QString confirmation = QStringLiteral("Другое456");
    QString message;
    QVERIFY(!flow.submit(password, confirmation, &message, &error));
    QCOMPARE(flow.stage(), game::AuthStage::Setup);
    QVERIFY(!message.isEmpty());
    QVERIFY(!message.contains(password));
    QVERIFY(!message.contains(confirmation));
    QVERIFY(!QFileInfo::exists(path));
}

void AuthFlowTest::cancelDoesNotCreateFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    game::AuthFlow flow(path);

    QString error;
    QVERIFY2(flow.start(&error), qPrintable(error));
    flow.cancel();
    QCOMPARE(flow.stage(), game::AuthStage::Cancelled);
    QVERIFY(!QFileInfo::exists(path));
}

void AuthFlowTest::setupThenLogin()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));
    const QString password = QStringLiteral("Пароль-2026");

    game::AuthFlow setup(path);
    QString error;
    QVERIFY2(setup.start(&error), qPrintable(error));
    QCOMPARE(setup.stage(), game::AuthStage::Setup);

    QString message;
    QVERIFY2(setup.submit(password, password, &message, &error), qPrintable(error));
    QCOMPARE(setup.stage(), game::AuthStage::Ready);
    QVERIFY(QFileInfo::exists(path));
    QVERIFY2(setup.credentials().validateFile(&error), qPrintable(error));

    game::AuthFlow login(path);
    QVERIFY2(login.start(&error), qPrintable(error));
    QCOMPARE(login.stage(), game::AuthStage::Login);
    QVERIFY2(login.submit(password, QString(), &message, &error), qPrintable(error));
    QCOMPARE(login.stage(), game::AuthStage::Ready);
}

void AuthFlowTest::wrongPasswordDoesNotOpenMenu()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));

    game::AuthFlow setup(path);
    QString error;
    QVERIFY2(setup.start(&error), qPrintable(error));
    QVERIFY2(setup.submit(QStringLiteral("Пароль-2026"),
                          QStringLiteral("Пароль-2026"), nullptr, &error), qPrintable(error));

    game::AuthFlow login(path);
    QVERIFY2(login.start(&error), qPrintable(error));
    QCOMPARE(login.stage(), game::AuthStage::Login);

    QString message;
    QVERIFY(!login.submit(QStringLiteral("Неверный"), QString(), &message, &error));
    QCOMPARE(login.stage(), game::AuthStage::Login);
    QVERIFY(login.stage() != game::AuthStage::Ready);
    QVERIFY(!message.isEmpty());
    QVERIFY(login.dataKey().isEmpty());

    QVERIFY(!login.submit(QStringLiteral("Тоже неверный"), QString(), &message, &error));
    QCOMPARE(login.stage(), game::AuthStage::Login);
    QVERIFY(!message.isEmpty());
    QVERIFY(login.dataKey().isEmpty());

    QVERIFY2(login.submit(QStringLiteral("Пароль-2026"), QString(), &message, &error),
             qPrintable(error));
    QCOMPARE(login.stage(), game::AuthStage::Ready);
    QCOMPARE(login.dataKey().size(), 32);
}

void AuthFlowTest::setupErrorAllowsRetry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));

    game::AuthFlow flow(path);
    QString error;
    QVERIFY2(flow.start(&error), qPrintable(error));
    QCOMPARE(flow.stage(), game::AuthStage::Setup);

    QString message;
    QVERIFY(!flow.submit(QStringLiteral("Пароль-2026"), QStringLiteral("Другое-2026"), &message, &error));
    QCOMPARE(flow.stage(), game::AuthStage::Setup);
    QVERIFY(!message.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
    QVERIFY(flow.dataKey().isEmpty());

    message.clear();
    error.clear();
    QVERIFY2(flow.submit(QStringLiteral("Пароль-2026"),
                         QStringLiteral("Пароль-2026"), &message, &error), qPrintable(error));
    QCOMPARE(flow.stage(), game::AuthStage::Ready);
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(flow.dataKey().size(), 32);
}

void AuthFlowTest::readKeyMaterialErrorDuringLoginSetsError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));

    game::AuthFlow setup(path);
    QString error;
    QVERIFY2(setup.start(&error), qPrintable(error));
    QVERIFY2(setup.submit(QStringLiteral("Пароль-2026"),
                          QStringLiteral("Пароль-2026"), nullptr, &error), qPrintable(error));

    game::AuthFlow login(path);
    QVERIFY2(login.start(&error), qPrintable(error));
    QCOMPARE(login.stage(), game::AuthStage::Login);

    QVERIFY(QFile::remove(path));

    QString message;
    QVERIFY(!login.submit(QStringLiteral("Пароль-2026"), QString(), &message, &error));
    QCOMPARE(login.stage(), game::AuthStage::Error);
    QVERIFY(!message.isEmpty());
    QVERIFY(login.dataKey().isEmpty());
}

void AuthFlowTest::corruptFileDeniesAccess()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("credentials.bin"));

    game::AuthFlow setup(path);
    QString error;
    QVERIFY2(setup.start(&error), qPrintable(error));
    QVERIFY2(setup.submit(QStringLiteral("Пароль-2026"),
                          QStringLiteral("Пароль-2026"), nullptr, &error), qPrintable(error));

    QByteArray corrupted = readFileBytes(path);
    QVERIFY(!corrupted.isEmpty());
    corrupted[0] = 'X';
    QVERIFY(writeFileBytes(path, corrupted));

    game::AuthFlow login(path);
    QVERIFY(!login.start(&error));
    QCOMPARE(login.stage(), game::AuthStage::Error);
    QVERIFY(!login.submit(QStringLiteral("Пароль-2026"), QString(), nullptr, &error));
    QCOMPARE(login.stage(), game::AuthStage::Error);
    QCOMPARE(readFileBytes(path), corrupted);
}

QTEST_GUILESS_MAIN(AuthFlowTest)

#include "authflow_tests.moc"
