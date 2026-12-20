#include "analysisdialog.h"

#include "storage/attempthistory.h"

#include <QAbstractItemView>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>

#include <utility>

namespace {

void configureTable(QTableWidget *table, const QStringList &headers){
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
}

void setRow(QTableWidget *table, int row, const QStringList &cells){
    table->insertRow(row);
    for (int column = 0; column < cells.size(); ++column){
        table->setItem(row, column, new QTableWidgetItem(cells.at(column)));
    }
}

QString scoreText(qint32 raw, qint64 maximum){
    return QStringLiteral("%1 / %2").arg(raw).arg(maximum);
}

}

AnalysisDialog::AnalysisDialog(QString historyPath, QWidget *parent, const QByteArray *dataKey)
    : QDialog(parent)
    , m_historyPath(std::move(historyPath))
    , m_dataKey(dataKey)
{
    setWindowTitle(QStringLiteral("Анализ прохождений"));
    resize(1040, 720);

    auto *layout = new QVBoxLayout(this);

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("analysisTabs"));

    m_casesTable = new QTableWidget(this);
    m_casesTable->setObjectName(QStringLiteral("casesTable"));
    configureTable(m_casesTable, {
        QStringLiteral("Ключ"),
        QStringLiteral("Название"),
        QStringLiteral("Тема"),
        QStringLiteral("Сложность"),
        QStringLiteral("Прохождений"),
        QStringLiteral("Завершено"),
        QStringLiteral("Лучший результат"),
        QStringLiteral("Лучший процент"),
        QStringLiteral("Последний результат"),
        QStringLiteral("Последний процент"),
        QStringLiteral("Первое сохранение"),
        QStringLiteral("Последнее сохранение")
    });
    auto *casesHeader = m_casesTable->horizontalHeader();
    casesHeader->setSectionResizeMode(QHeaderView::Interactive);
    casesHeader->setStretchLastSection(false);
    casesHeader->setMinimumSectionSize(100);
    m_casesTable->setColumnHidden(0, true);
    const int caseColumnWidths[] = {150, 240, 200, 120, 140, 130, 180, 160, 190, 170, 220, 220};
    for (int column = 0; column < m_casesTable->columnCount(); ++column) {
        casesHeader->resizeSection(column, caseColumnWidths[column]);
    }
    m_casesTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_casesTable->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    tabs->addTab(m_casesTable, QStringLiteral("По кейсам"));

    layout->addWidget(tabs, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setWordWrap(true);
    layout->addWidget(m_statusLabel);

    auto *buttons = new QHBoxLayout();
    m_csvButton = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    m_csvButton->setObjectName(QStringLiteral("exportCsvButton"));
    m_txtButton = new QPushButton(QStringLiteral("Экспорт TXT"), this);
    m_txtButton->setObjectName(QStringLiteral("exportTxtButton"));
    buttons->addWidget(m_csvButton);
    buttons->addWidget(m_txtButton);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    connect(m_csvButton, &QPushButton::clicked, this, &AnalysisDialog::exportCsv);
    connect(m_txtButton, &QPushButton::clicked, this, &AnalysisDialog::exportTxt);

    loadAnalysis();
}

const game::AttemptReport &AnalysisDialog::report() const
{
    return m_report;
}

void AnalysisDialog::showEmptyState(const QString &message){
    m_report = game::AttemptReport();
    m_casesTable->setRowCount(0);
    m_statusLabel->setText(message);
    m_csvButton->setEnabled(false);
    m_txtButton->setEnabled(false);
}

void AnalysisDialog::loadAnalysis(){
    game::AttemptHistoryStore store(m_historyPath, m_dataKey);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    if (!store.load(&attempts, &error)){
        showEmptyState(QStringLiteral("Не удалось загрузить историю прохождений. Отчёт недоступен."));
        return;
    }

    m_report = game::buildAttemptReport(attempts);

    m_casesTable->setRowCount(0);
    for (const game::AttemptReportCase &item : m_report.cases){
        setRow(m_casesTable, m_casesTable->rowCount(), {
            item.caseKey,
            item.caseTitle,
            item.caseTheme,
            QString::number(item.difficulty),
            QString::number(item.attemptsCount),
            QString::number(item.completedCount),
            scoreText(item.bestScoreRaw, item.bestScoreMax),
            QStringLiteral("%1%").arg(item.bestPercent),
            scoreText(item.lastScoreRaw, item.lastScoreMax),
            QStringLiteral("%1%").arg(item.lastPercent),
            item.firstSavedAt,
            item.lastSavedAt
        });
    }

    if (attempts.isEmpty()){
        showEmptyState(QStringLiteral("История прохождений пока пуста. Отчёт недоступен."));
        return;
    }

    m_statusLabel->clear();
    m_csvButton->setEnabled(true);
    m_txtButton->setEnabled(true);
}

void AnalysisDialog::exportCsv(){
    exportReport(game::AttemptReportFormat::Csv);
}

void AnalysisDialog::exportTxt(){
    exportReport(game::AttemptReportFormat::Txt);
}

void AnalysisDialog::exportReport(game::AttemptReportFormat format){
    if (m_report.summary.attemptsCount == 0){
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Сохранить отчёт"),
        QString(),
        game::attemptReportFilter(format));
    if (path.isEmpty()){
        return;
    }

    QString filePath = path;
    const QString suffix = format == game::AttemptReportFormat::Csv
        ? QStringLiteral("csv")
        : QStringLiteral("txt");
    if (QFileInfo(filePath).suffix().isEmpty()){
        filePath.append(QLatin1Char('.'));
        filePath.append(suffix);
    }

    QString error;
    if (!game::writeAttemptReport(filePath, m_report, format, &error)){
        QMessageBox::warning(this, QStringLiteral("Ошибка сохранения"), error);
        return;
    }

    m_statusLabel->setText(QStringLiteral("Отчёт сохранён: %1").arg(QFileInfo(filePath).fileName()));
}
