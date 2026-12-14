#include "seedcases.h"

#include <QCoreApplication>
#include <QStringList>
#include <QTextStream>

#ifndef GAME_CASES_SOURCE
#error "GAME_CASES_SOURCE must point to cases_source.md"
#endif

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();

    if (arguments.size() < 2 || arguments.size() > 3) {
        QTextStream(stderr)
            << "Использование: " << arguments.value(0)
            << " <тестовая-папка> [cases_source.md]\n"
            << "ТЕСТОВАЯ утилита: загружает CASE-001—CASE-005 в <тестовая-папка>/cases.bin.\n"
            << "Создаёт НЕЗАШИФРОВАННУЮ тестовую базу (legacy IBCS). Не использует пользовательский пароль/ключ.\n"
            << "Существующий cases.bin не перезаписывается, credentials.bin не изменяется.\n";
        return 2;
    }

    const QString testDirectory = arguments.at(1);
    const QString sourcePath = arguments.size() == 3
            ? arguments.at(2)
            : QStringLiteral(GAME_CASES_SOURCE);

    game::tools::SeedCasesResult result;
    const bool ok = game::tools::seedCases(testDirectory, sourcePath, &result);

    QTextStream out(ok ? stdout : stderr);
    out << result.message << '\n';
    if (ok) {
        out << (result.credentialsFound
                ? "credentials.bin уже существует и оставлен без изменений.\n"
                : "credentials.bin отсутствует и не создавался.\n");
    }
    return ok ? 0 : 1;
}
