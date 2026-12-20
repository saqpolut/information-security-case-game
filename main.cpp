#include "auth/authflow.h"
#include "mainwindow.h"
#include "security/sensitivebytes.h"
#include "storage/casestore.h"
#include "storage/selectedstore.h"
#include "tools/seedcases.h"
#include "ui/authdialog.h"

#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocale>
#include <QMessageBox>
#include <QTranslator>

#include <exception>

int main(int argc, char *argv[]){
    QApplication app(argc, argv);

    QTranslator qtTranslator;
    if (qtTranslator.load(QLocale::Russian, QStringLiteral("qtbase"), QStringLiteral("_"),
                          QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(&qtTranslator);
    }

    game::AuthFlow flow;
    QString error;
    if (!flow.start(&error)) {
        QMessageBox::critical(nullptr, QStringLiteral("Вход"), error);
        return 1;
    }

    AuthDialog dialog(&flow);
    if (dialog.exec() != QDialog::Accepted || flow.stage() != game::AuthStage::Ready){
        return 0;
    }

    game::SensitiveBytes dataKey = flow.takeDataKey();
    flow.clearSensitiveData();

    const QString casesPath = game::CaseStore::defaultPath();
    if (QFileInfo::exists(casesPath)){
        QFile probe(casesPath);
        if (!probe.open(QIODevice::ReadOnly)){
            QMessageBox::critical(nullptr,
                                QStringLiteral("Защита данных"),
                                QStringLiteral("Не удалось проверить данные приложения.\n"
                                               "Основное окно не будет открыто.")
            );
            dataKey.clear();
            return 1;
        }
        const QByteArray prefix = probe.read(16);
        probe.close();

        if (prefix.startsWith("IBENC1")){

            game::CaseStore store(casesPath, &dataKey.bytes());
            game::FileHeader header;
            QString checkError;
            if (!store.readHeader(&header, &checkError)){
                QMessageBox::critical(nullptr,
                                    QStringLiteral("Защита данных"),
                                    QStringLiteral("Не удалось открыть базу кейсов.\n%1\nСуществующие данные не изменялись.")
                                        .arg(checkError.isEmpty()
                                                 ? QStringLiteral("Файл повреждён или имеет неподдерживаемый формат.")
                                                 : checkError));
                dataKey.clear();
                return 1;
            }
        }else if (prefix.startsWith("IBCS") || prefix.startsWith("IBS2")){

            game::CaseStore store(casesPath, &dataKey.bytes());
            game::FileHeader header;
            QString checkError;
            if (!store.readHeader(&header, &checkError)){
                QMessageBox::critical(nullptr,
                                    QStringLiteral("Защита данных"),
                                    QStringLiteral("Не удалось открыть базу кейсов.\n%1\nСуществующие данные не изменялись.")
                                        .arg(checkError.isEmpty()
                                                 ? QStringLiteral("Файл повреждён или имеет неподдерживаемый формат.")
                                                 : checkError));
                dataKey.clear();
                return 1;
            }
            QString migErr;
            if (!store.migrateLegacyPlaintextToEncrypted(&migErr)){
                QMessageBox::critical(nullptr,
                                    QStringLiteral("Защита данных"),
                                    QStringLiteral("Не удалось подготовить данные приложения к безопасной работе.\n%1\nСуществующие данные не изменялись.")
                                        .arg(migErr));
                dataKey.clear();
                return 1;
            }
        }else{
            QMessageBox::critical(nullptr,
                                QStringLiteral("Защита данных"),
                                QStringLiteral("Не удалось открыть данные приложения: данные повреждены или имеют неподдерживаемый формат.\n"
                                                "Основное окно не будет открыто. Существующие данные не изменялись.")
            );

            dataKey.clear();
            return 1;
        }
    }
    {
        const QString bundledSource = QStringLiteral(":/cases_source.md");
        game::tools::SeedCasesResult seedResult;
        if (!game::tools::syncBuiltInCases(casesPath, bundledSource, &dataKey.bytes(), &seedResult)){
            QMessageBox::critical(nullptr,
                                QStringLiteral("Кейсы"),
                                seedResult.message.isEmpty() ? QStringLiteral("Не удалось подготовить учебные кейсы.") : seedResult.message
            );
            dataKey.clear();
            return 1;
        }
    }

    const QString selectedPath = game::SelectedStore::defaultPath();
    if (QFileInfo::exists(selectedPath)){
        game::SelectedStore selectedStore(casesPath, selectedPath, &dataKey.bytes());
        QString rebuildError;
        if (!selectedStore.rebuild(&rebuildError)){
            QMessageBox::critical(nullptr,
                                QStringLiteral("Тренировка"),
                                QStringLiteral("Не удалось обновить файл тренировки. %1").arg(rebuildError)
            );
            dataKey.clear();
            return 1;
        }
    }

    MainWindow window(QString(), nullptr, std::move(dataKey));
    window.show();

    int rc = 0;
    try {
        rc = app.exec();
    } catch (const std::exception &exception) {
        QMessageBox::critical(nullptr,
                              QStringLiteral("Непредвиденная ошибка"),
                              QStringLiteral("Работа программы прервана из-за внутренней ошибки: %1")
                                  .arg(QString::fromUtf8(exception.what())));
        rc = 1;
    } catch (...) {
        QMessageBox::critical(nullptr,
                              QStringLiteral("Непредвиденная ошибка"),
                              QStringLiteral("Работа программы прервана из-за неизвестной внутренней ошибки."));
        rc = 1;
    }

    return rc;
}