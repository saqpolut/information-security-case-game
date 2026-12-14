#include "historydialog.h"

#include "storage/attempthistory.h"

#include <QDateTime>
#include <QHeaderView>
#include <QLabel>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimeZone>
#include <QVBoxLayout>

namespace {

QString displayDateTime(const QString &iso){
    const QDateTime dateTime = QDateTime::fromString(iso, Qt::ISODate);
    if (!dateTime.isValid()) {
        return iso;
    }

    static const QRegularExpression utcZ(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z$"));
    if (utcZ.match(iso).hasMatch()) {
        return dateTime.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'"));
    }

    static const QRegularExpression noZone(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}$"));
    if (noZone.match(iso).hasMatch()) {
        const QTimeZone novosibirsk("Asia/Novosibirsk");
        if (novosibirsk.isValid()) {
            const QDateTime local(dateTime.date(), dateTime.time(), novosibirsk);
            if (local.isValid()) {
                return local.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'"));
            }
        }
        return iso + QStringLiteral(" (часовой пояс не определён)");
    }

    return iso;
}

} // namespace

HistoryDialog::HistoryDialog(QString historyPath, QWidget *parent, const QByteArray *dataKey)
    : QDialog(parent)
    , m_historyPath(std::move(historyPath))
    , m_dataKey(dataKey){
    setWindowTitle(QStringLiteral("История прохождений"));
    resize(980, 700);

    auto *layout = new QVBoxLayout(this);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Дата и время"),
        QStringLiteral("Ключ"),
        QStringLiteral("Название"),
        QStringLiteral("Попытка"),
        QStringLiteral("Баллы"),
        QStringLiteral("Процент")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setVisible(false);
    m_table->setColumnHidden(1, true);
    layout->addWidget(m_table, 2);

    auto *detailsLabel = new QLabel(QStringLiteral("Детали выбранной попытки"), this);
    layout->addWidget(detailsLabel);

    m_details = new QTextBrowser(this);
    m_details->setOpenExternalLinks(false);
    layout->addWidget(m_details, 3);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    layout->addWidget(m_statusLabel);

    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int currentRow, int, int, int) { showDetailsForRow(currentRow); });

    loadHistory();
}

void HistoryDialog::showEmptyState(const QString &message){
    m_table->setRowCount(0);
    m_details->setPlainText(QStringLiteral("Выберите попытку в списке, чтобы увидеть детали."));
    m_statusLabel->setText(message);
}

void HistoryDialog::loadHistory(){
    game::AttemptHistoryStore store(m_historyPath, m_dataKey);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    if (!store.load(&attempts, &error)) {
        showEmptyState(QStringLiteral("Не удалось загрузить историю прохождений. Попробуйте ещё раз."));
        return;
    }

    m_table->setRowCount(attempts.size());
    for (int row = 0; row < attempts.size(); ++row) {
        const game::CaseAttemptRecord &attempt = attempts.at(attempts.size() - 1 - row);
        auto setItem = [this, row](int column, const QString &text) {
            auto *item = new QTableWidgetItem(text);
            m_table->setItem(row, column, item);
        };
        setItem(0, displayDateTime(attempt.savedAtIso8601));
        setItem(1, attempt.caseKey);
        setItem(2, attempt.caseTitle);
        setItem(3, QString::number(attempt.attemptNumber));
        setItem(4, QStringLiteral("%1 / %2")
                        .arg(attempt.scoreRaw)
                        .arg(attempt.scoreMax));
        setItem(5, QStringLiteral("%1%").arg(attempt.percent));

        m_table->item(row, 0)->setData(Qt::UserRole, attempts.size() - 1 - row);
    }

    if (attempts.isEmpty()) {
        showEmptyState(QStringLiteral("История прохождений пока пуста."));
        return;
    }

    m_statusLabel->setText(QStringLiteral("Записей в истории: %1. Новые записи показаны сверху.").arg(attempts.size()));
    m_table->selectRow(0);
    showDetailsForRow(0);
}

void HistoryDialog::showDetailsForRow(int row){
    if (row < 0 || row >= m_table->rowCount() || !m_table->item(row, 0)) {
        m_details->setPlainText(QStringLiteral("Выберите попытку в списке, чтобы увидеть детали."));
        return;
    }

    game::AttemptHistoryStore store(m_historyPath, m_dataKey);
    QVector<game::CaseAttemptRecord> attempts;
    QString error;
    if (!store.load(&attempts, &error)) {
        m_details->setPlainText(QStringLiteral("Не удалось загрузить детали попытки. Попробуйте ещё раз."));
        return;
    }

    const int index = m_table->item(row, 0)->data(Qt::UserRole).toInt();
    if (index < 0 || index >= attempts.size()) {
        m_details->setPlainText(QStringLiteral("Не удалось показать детали выбранной попытки."));
        return;
    }

    const game::CaseAttemptRecord &attempt = attempts.at(index);
    QString html;
    html += QStringLiteral("<b>%1</b><br>").arg(attempt.caseTitle.toHtmlEscaped());
    html += QStringLiteral("Тема: %1<br>").arg(attempt.caseTheme.toHtmlEscaped());
    html += QStringLiteral("Сложность: %1<br>").arg(attempt.caseDifficulty);
    html += QStringLiteral("Дата и время: %1<br>").arg(displayDateTime(attempt.savedAtIso8601).toHtmlEscaped());
    html += QStringLiteral("Попытка: %1<br>").arg(attempt.attemptNumber);
    html += QStringLiteral("Результат: %1 из %2 (%3%)<br><br>")
            .arg(attempt.scoreRaw)
            .arg(attempt.scoreMax)
            .arg(attempt.percent);

    for (const game::AttemptStageSnapshot &stage : attempt.stages) {
        const game::AttemptOptionSnapshot &option = stage.selectedOption;
        html += QStringLiteral("<b>Этап %1</b><br>").arg(static_cast<int>(stage.stageIndex) + 1);
        html += QStringLiteral("%1<br>").arg(stage.stageText.toHtmlEscaped());
        html += QStringLiteral("<b>Выбранный вариант:</b> %1<br>")
                .arg(option.text.toHtmlEscaped());
        html += QStringLiteral("Баллы: %1<br>").arg(option.points);
        html += QStringLiteral("Последствие: %1<br>").arg(option.consequence.toHtmlEscaped());
        html += QStringLiteral("Объяснение: %1<br><br>").arg(option.explanation.toHtmlEscaped());
    }

    m_details->setHtml(html);
}