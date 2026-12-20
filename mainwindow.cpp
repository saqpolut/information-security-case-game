#include "mainwindow.h"
#include "./ui_mainwindow.h"

#include "ui/analysisdialog.h"
#include "ui/caseadddialog.h"
#include "ui/caseeditor.h"
#include "ui/gamedialog.h"
#include "ui/historydialog.h"
#include "storage/attempthistory.h"
#include "storage/selectedstore.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QStringListModel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>

#include <utility>

namespace {

QString selectedPathFor(const QString &primaryPath){
    const QFileInfo info(primaryPath);
    return QDir(info.absolutePath()).filePath(QStringLiteral("selected_cases.bin"));
}

} // namespace

MainWindow::MainWindow(QString casesPath, QWidget *parent, game::SensitiveBytes dataKey)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_dataKey(std::move(dataKey))
    , m_view(std::move(casesPath), &m_dataKey.bytes())
    , m_selectedView(selectedPathFor(m_view.casesPath()), &m_dataKey.bytes())
{
    ui->setupUi(this);
    m_query.pageSize = game::CaseStore::defaultPageSize;

    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("Файл"));
    fileMenu->addAction(QStringLiteral("Тренировка"), this, &MainWindow::showTraining);
    fileMenu->addAction(QStringLiteral("История прохождений"), this, &MainWindow::showHistory);
    fileMenu->addAction(QStringLiteral("Анализ прохождений"), this, &MainWindow::showAnalysis);
    fileMenu->addAction(QStringLiteral("Выход"), this, &QWidget::close);

    QMenu *casesMenu = menuBar()->addMenu(QStringLiteral("Кейсы"));
    casesMenu->addAction(QStringLiteral("Показать список"), this, &MainWindow::showCases);
    casesMenu->addAction(QStringLiteral("Добавить кейс"), this, &MainWindow::addCase);
    casesMenu->addAction(QStringLiteral("Изменить кейс"), this, &MainWindow::editSelectedCase);
    casesMenu->addAction(QStringLiteral("Удалить кейс"), this, &MainWindow::deleteSelectedCase);
    casesMenu->addAction(QStringLiteral("Пройти кейс"), this, &MainWindow::playCase);

    auto *layout = new QVBoxLayout(ui->centralwidget);
    auto *title = new QLabel(QStringLiteral("Главное меню"), ui->centralwidget);
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    auto *filterLayout = new QHBoxLayout;
    filterLayout->addWidget(new QLabel(QStringLiteral("Название:"), ui->centralwidget));
    m_titleEdit = new QLineEdit(ui->centralwidget);
    m_titleEdit->setPlaceholderText(QStringLiteral("часть названия"));
    filterLayout->addWidget(m_titleEdit);

    filterLayout->addWidget(new QLabel(QStringLiteral("Сложность:"), ui->centralwidget));
    m_difficultyBox = new QComboBox(ui->centralwidget);
    m_difficultyBox->addItem(QStringLiteral("Любая"), QVariant());
    m_difficultyBox->addItem(QStringLiteral("1"), 1);
    m_difficultyBox->addItem(QStringLiteral("2"), 2);
    m_difficultyBox->addItem(QStringLiteral("3"), 3);
    filterLayout->addWidget(m_difficultyBox);

    filterLayout->addWidget(new QLabel(QStringLiteral("Статус:"), ui->centralwidget));
    m_statusBox = new QComboBox(ui->centralwidget);
    m_statusBox->addItem(QStringLiteral("Любой"), QVariant());
    m_statusBox->addItem(QStringLiteral("Не начат"),
                         static_cast<int>(game::CaseStatus::NotStarted));
    m_statusBox->addItem(QStringLiteral("Ниже порога"),
                         static_cast<int>(game::CaseStatus::BelowThreshold));
    m_statusBox->addItem(QStringLiteral("Пройден"),
                         static_cast<int>(game::CaseStatus::Passed));
    filterLayout->addWidget(m_statusBox);

    filterLayout->addWidget(new QLabel(QStringLiteral("Сортировка:"), ui->centralwidget));
    m_sortBox = new QComboBox(ui->centralwidget);
    m_sortBox->addItem(QStringLiteral("Без сортировки"),
                       static_cast<int>(game::SortField::None));
    m_sortBox->addItem(QStringLiteral("По теме"),
                       static_cast<int>(game::SortField::Theme));
    m_sortBox->addItem(QStringLiteral("По сложности"),
                       static_cast<int>(game::SortField::Difficulty));
    m_sortBox->addItem(QStringLiteral("По лучшему проценту"),
                       static_cast<int>(game::SortField::BestPercent));
    filterLayout->addWidget(m_sortBox);

    filterLayout->addWidget(new QLabel(QStringLiteral("Направление:"), ui->centralwidget));
    m_directionBox = new QComboBox(ui->centralwidget);
    m_directionBox->addItem(QStringLiteral("По возрастанию"), false);
    m_directionBox->addItem(QStringLiteral("По убыванию"), true);
    m_directionBox->setEnabled(false);
    filterLayout->addWidget(m_directionBox);

    auto *applyFilterButton = new QPushButton(QStringLiteral("Применить"), ui->centralwidget);
    filterLayout->addWidget(applyFilterButton);
    layout->addLayout(filterLayout);



    m_table = new QTableWidget(0, 6, ui->centralwidget);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Ключ"),
                                        QStringLiteral("№"),
                                        QStringLiteral("Название"),
                                        QStringLiteral("Тема"),
                                        QStringLiteral("Сложность"),
                                        QStringLiteral("Прогресс")});
    m_table->setColumnHidden(0, true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setMinimumSectionSize(50);
    m_table->setWordWrap(true);
    m_table->setTextElideMode(Qt::ElideNone);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_table->setColumnWidth(0, 90);
    m_table->setColumnWidth(1, 50);
    m_table->setColumnWidth(2, 320);
    m_table->setColumnWidth(3, 130);
    m_table->setColumnWidth(4, 90);
    m_table->setColumnWidth(5, 230);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(m_table);

    m_table->horizontalHeader()->viewport()->installEventFilter(this);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionResized, this,
            [this](int, int, int) {
                if (!m_adjustingTableColumns && m_table) {
                    m_table->resizeRowsToContents();
                }
            });

    auto *navigationLayout = new QHBoxLayout;
    auto *listButton = new QPushButton(QStringLiteral("Показать список"), ui->centralwidget);
    auto *addButton = new QPushButton(QStringLiteral("Добавить кейс"), ui->centralwidget);
    auto *editButton = new QPushButton(QStringLiteral("Изменить кейс"), ui->centralwidget);
    auto *deleteButton = new QPushButton(QStringLiteral("Удалить кейс"), ui->centralwidget);
    auto *playButton = new QPushButton(QStringLiteral("Пройти кейс"), ui->centralwidget);
    navigationLayout->addWidget(listButton);
    navigationLayout->addWidget(addButton);
    navigationLayout->addWidget(editButton);
    navigationLayout->addWidget(deleteButton);
    navigationLayout->addWidget(playButton);
    layout->addLayout(navigationLayout);

    m_statusLabel = new QLabel(ui->centralwidget);
    m_statusLabel->setWordWrap(true);
    layout->addWidget(m_statusLabel);


    connect(listButton, &QPushButton::clicked, this, &MainWindow::showCases);
    connect(addButton, &QPushButton::clicked, this, &MainWindow::addCase);
    connect(editButton, &QPushButton::clicked, this, &MainWindow::editSelectedCase);
    connect(deleteButton, &QPushButton::clicked, this, &MainWindow::deleteSelectedCase);
    connect(playButton, &QPushButton::clicked, this, &MainWindow::playCase);
    connect(applyFilterButton, &QPushButton::clicked, this, &MainWindow::applyListQuery);
    connect(m_titleEdit, &QLineEdit::returnPressed, this, &MainWindow::applyListQuery);
    connect(m_difficultyBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyListQuery);
    connect(m_statusBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyListQuery);
    connect(m_sortBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyListQuery);
    connect(m_directionBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyListQuery);
}

MainWindow::~MainWindow(){
    m_dataKey.clear();
    delete ui;
}

void MainWindow::closeEvent(QCloseEvent *event){
    m_dataKey.clear();
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event){
    if (m_table && watched == m_table->horizontalHeader()->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                for (int index = 0; index < m_table->columnCount(); ++index) {
                    m_headerSectionWidths[static_cast<std::size_t>(index)] =
                        m_table->horizontalHeader()->sectionSize(index);
                }
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                for (int index = 0; index < m_table->columnCount(); ++index) {
                    if (m_table->horizontalHeader()->sectionSize(index)
                        != m_headerSectionWidths[static_cast<std::size_t>(index)]) {
                        m_tableColumnsAdjustedByUser = true;
                        m_table->resizeRowsToContents();
                        break;
                    }
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::resizeEvent(QResizeEvent *event){
    QMainWindow::resizeEvent(event);
    updateTableColumnWidths();
    if (m_table) {
        m_table->resizeRowsToContents();
    }
}

void MainWindow::updateTableColumnWidths(){
    if (!m_table || m_tableColumnsAdjustedByUser) {
        return;
    }

    int viewportWidth = m_table->viewport()->width();
    if (viewportWidth <= 0) {
        viewportWidth = m_table->width();
    }
    if (viewportWidth <= 0) {
        return;
    }

    constexpr int keyWidth = 90;
    constexpr int numberWidth = 50;
    constexpr int themeWidth = 130;
    constexpr int difficultyWidth = 90;
    constexpr int progressWidth = 230;
    constexpr int minimumTitleWidth = 220;
    const int fixedWidth = keyWidth + numberWidth + themeWidth + difficultyWidth + progressWidth;
    const int titleWidth = qMax(minimumTitleWidth, viewportWidth - fixedWidth);

    m_adjustingTableColumns = true;
    m_table->setColumnWidth(0, keyWidth);
    m_table->setColumnWidth(1, numberWidth);
    m_table->setColumnWidth(2, titleWidth);
    m_table->setColumnWidth(3, themeWidth);
    m_table->setColumnWidth(4, difficultyWidth);
    m_table->setColumnWidth(5, progressWidth);
    m_adjustingTableColumns = false;
}

void MainWindow::showCases(){
    m_listSource = ListSource::Primary;
    refreshThemeSuggestions();
    m_query = buildQuery();
    m_directionBox->setEnabled(m_query.sortField != game::SortField::None);
    showCurrentList();
}

void MainWindow::findByKey(){
    const QString key = m_keyEdit ? m_keyEdit->text().trimmed() : QString();
    if (key.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Введите ключ кейса в формате CASE-NNN."));
        return;
    }

    m_listSource = ListSource::Primary;
    const game::CaseRequestResult found = m_view.find(key);
    if (found.status == game::CaseRequestStatus::NotFound) {
        fillTable({});
        m_statusLabel->setText(found.message.isEmpty()
                               ? QStringLiteral("Кейс не найден.")
                               : found.message);
        return;
    }
    if (found.status != game::CaseRequestStatus::Ok) {
        showError(found.message);
        return;
    }

    fillTable(found.records);
    m_statusLabel->setText(QStringLiteral("Найден кейс: %1.").arg(found.records.first().key));
}

const game::CaseView &MainWindow::activeView() const{
    return m_listSource == ListSource::Selected ? m_selectedView : m_view;
}

void MainWindow::refreshThemeSuggestions(){}

game::QuerySpec MainWindow::buildQuery() const{
    game::QuerySpec spec;
    spec.pageNumber = 0;
    spec.pageSize = 100000;

    const QString titleNeedle = m_titleEdit ? m_titleEdit->text().trimmed() : QString();
    if (!titleNeedle.isEmpty()) {
        spec.filter.title = titleNeedle;
    }

    const QVariant difficulty = m_difficultyBox->currentData();
    if (difficulty.isValid()) {
        spec.filter.difficulty = static_cast<quint8>(difficulty.toInt());
    }

    const QVariant status = m_statusBox->currentData();
    if (status.isValid()) {
        spec.filter.status = static_cast<game::CaseStatus>(status.toInt());
    }

    spec.sortField = static_cast<game::SortField>(m_sortBox->currentData().toInt());
    spec.descending = m_directionBox->currentData().toBool();
    return spec;
}

void MainWindow::applyListQuery()
{
    m_query = buildQuery();
    m_directionBox->setEnabled(m_query.sortField != game::SortField::None);
    showCurrentList();
}

void MainWindow::showCurrentList()
{
    const game::CaseRequestResult result = activeView().query(m_query);
    if (result.status != game::CaseRequestStatus::Ok) {
        showError(result.message);
        return;
    }
    fillTable(result.records);
    if (result.records.isEmpty()) {
        m_statusLabel->setText(m_listSource == ListSource::Selected
                               ? QStringLiteral("По выбранным условиям ничего не найдено.")
                               : QStringLiteral("Кейсы по выбранным условиям не найдены."));
    } else {
        m_statusLabel->setText(QStringLiteral("Показано кейсов: %1.").arg(QString::number(result.records.size())));
    }
}


void MainWindow::addCase(){
    game::CaseEditor editor(m_view.casesPath(), &m_dataKey.bytes());
    CaseAddDialog dialog(&editor, this);
    if (dialog.exec() == QDialog::Accepted) {
        showCases();
    }
}

void MainWindow::editSelectedCase(){
    const int row = m_table->currentRow();
    if (row < 0) {
        m_statusLabel->setText(QStringLiteral("Выберите кейс в списке для изменения."));
        return;
    }

    const QTableWidgetItem *keyItem = m_table->item(row, 0);
    if (!keyItem) {
        m_statusLabel->setText(QStringLiteral("Не удалось определить выбранный кейс."));
        return;
    }

    const game::CaseRequestResult found = m_view.find(keyItem->text());
    if (found.status != game::CaseRequestStatus::Ok || found.records.isEmpty()) {
        if (found.status == game::CaseRequestStatus::NotFound) {
            m_statusLabel->setText(found.message);
        } else {
            showError(found.message);
        }
        return;
    }

    game::CaseEditor editor(m_view.casesPath(), &m_dataKey.bytes());
    CaseAddDialog dialog(&editor, found.records.first(), this);
    if (dialog.exec() == QDialog::Accepted) {
        showCases();
    }
}

void MainWindow::playCase(){
    if (m_listSource != ListSource::Primary) {
        m_statusLabel->setText(
            QStringLiteral("Прохождение кейса доступно только из основного списка. Нажмите «Показать список»."));
        return;
    }

    const int row = m_table->currentRow();
    if (row < 0) {
        m_statusLabel->setText(QStringLiteral("Выберите кейс в списке для прохождения."));
        return;
    }

    const QTableWidgetItem *keyItem = m_table->item(row, 0);
    if (!keyItem) {
        m_statusLabel->setText(QStringLiteral("Не удалось определить выбранный кейс."));
        return;
    }

    const game::CaseRequestResult found = m_view.find(keyItem->text());
    if (found.status != game::CaseRequestStatus::Ok || found.records.isEmpty()) {
        if (found.status == game::CaseRequestStatus::NotFound) {
            m_statusLabel->setText(found.message);
        } else {
            showError(found.message);
        }
        return;
    }

    GameDialog dialog(m_view.casesPath(), found.records.first(), this, &m_dataKey.bytes());
    dialog.exec();
    if (dialog.saved()) {
        showCases();
        m_statusLabel->setText(QStringLiteral("Результат прохождения сохранён."));
    }
}

void MainWindow::deleteSelectedCase(){
    const int row = m_table->currentRow();
    if (row < 0) {
        m_statusLabel->setText(QStringLiteral("Выберите кейс в списке для удаления."));
        return;
    }

    const QTableWidgetItem *keyItem = m_table->item(row, 0);
    if (!keyItem) {
        m_statusLabel->setText(QStringLiteral("Не удалось определить выбранный кейс."));
        return;
    }

    const game::CaseRequestResult found = m_view.find(keyItem->text());
    if (found.status != game::CaseRequestStatus::Ok || found.records.isEmpty()) {
        if (found.status == game::CaseRequestStatus::NotFound) {
            m_statusLabel->setText(found.message);
        } else {
            showError(found.message);
        }
        return;
    }

    const game::CaseRecord &record = found.records.first();
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this,
        QStringLiteral("Удаление кейса"),
        QStringLiteral("Удалить кейс «%1»?\nДействие нельзя отменить.").arg(record.title),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    game::CaseEditor editor(m_view.casesPath(), &m_dataKey.bytes());
    const game::CaseRemoveResult result = editor.removeCase(record.key);
    if (!result.ok) {
        m_statusLabel->setText(result.message);
        QMessageBox::warning(this, QStringLiteral("Удаление кейса"), result.message);
        return;
    }

    showCases();
    m_statusLabel->setText(QStringLiteral("Кейс «%1» удалён.").arg(record.title));
}

void MainWindow::showTraining(){
    if (!QFileInfo::exists(m_view.casesPath())) {
        const QString message = QStringLiteral("Пока нет кейсов для тренировки.");
        m_statusLabel->setText(message);
        QMessageBox::warning(this, QStringLiteral("Тренировка"), message);
        return;
    }

    game::SelectedStore store(m_view.casesPath(), m_selectedView.casesPath(), &m_dataKey.bytes());
    QString error;
    if (!store.rebuild(&error)) {
        const QString message = QStringLiteral("Не удалось подготовить тренировку. Попробуйте ещё раз.");
        m_statusLabel->setText(message);
        QMessageBox::warning(this, QStringLiteral("Тренировка"), message);
        return;
    }

    quint32 count = 0;
    QString countError;
    if (!store.countRecords(&count, &countError)) {
        const QString message = QStringLiteral("Не удалось загрузить кейсы для тренировки. Попробуйте ещё раз.");
        m_statusLabel->setText(message);
        QMessageBox::warning(this, QStringLiteral("Тренировка"), message);
        return;
    }

    m_listSource = ListSource::Selected;
    refreshThemeSuggestions();
    m_query = buildQuery();
    m_directionBox->setEnabled(m_query.sortField != game::SortField::None);
    fillTable({});
    if (count == 0) {
        m_statusLabel->setText(QStringLiteral("Подходящих кейсов для тренировки нет."));
        return;
    }

    showCurrentList();
    if (m_listSource == ListSource::Selected) {
        m_statusLabel->setText(QStringLiteral("Тренировка: показаны кейсы, которые ещё не проходились или имеют лучший результат ниже 60%. Показано кейсов: %1.")
                               .arg(count));
    }
}

void MainWindow::showHistory(){
    const QString historyPath = game::AttemptHistoryStore::defaultPathForCasesPath(m_view.casesPath());
    HistoryDialog dialog(historyPath, this, &m_dataKey.bytes());
    dialog.exec();
}

void MainWindow::showAnalysis(){
    const QString historyPath = game::AttemptHistoryStore::defaultPathForCasesPath(m_view.casesPath());
    AnalysisDialog dialog(historyPath, this, &m_dataKey.bytes());
    dialog.exec();
}

void MainWindow::fillTable(const QVector<game::CaseRecord> &records){
    m_table->setRowCount(0);
    for (int index = 0; index < records.size(); ++index) {
        const game::CaseRecord &record = records.at(index);
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const QStringList cells = game::CaseView::row(record);
        m_table->setItem(row, 0, new QTableWidgetItem(cells.value(0)));
        const int displayNumber = index + 1;
        m_table->setItem(row, 1, new QTableWidgetItem(QString::number(displayNumber)));
        for (int column = 1; column < cells.size(); ++column) {
            m_table->setItem(row, column + 1, new QTableWidgetItem(cells.at(column)));
        }
    }
    updateTableColumnWidths();
    m_table->resizeRowsToContents();
}

void MainWindow::showError(const QString &message)
{
    m_statusLabel->setText(message);
    QMessageBox::warning(this, QStringLiteral("Ошибка"), message);
}