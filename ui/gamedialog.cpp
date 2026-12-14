#include "gamedialog.h"

#include "storage/casestore.h"
#include "ui/optionshuffle.h"

#include <QDateTime>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

namespace {

QString pointsText(qint16 points){
    const QString prefix = points > 0 ? QStringLiteral("+") : QString();
    return prefix + QString::number(points);
}

GameDialog::RandomPick defaultPick(){
    return [](int bound) {
        return QRandomGenerator::global()->bounded(bound);
    };
}

} // namespace

GameDialog::GameDialog(const QString &casesPath, const game::CaseRecord &record, QWidget *parent,
                       const QByteArray *dataKey)
    : GameDialog(casesPath, record, defaultPick(), parent, QString(), dataKey){}

GameDialog::GameDialog(const QString &casesPath, const game::CaseRecord &record,
                       RandomPick pickIndex, QWidget *parent, QString historyPath,
                       const QByteArray *dataKey)
    : QDialog(parent)
    , m_casesPath(casesPath)
    , m_dataKey(dataKey)
    , m_historyPath(historyPath.isEmpty() ? game::AttemptHistoryStore::defaultPathForCasesPath(casesPath)
                                          : std::move(historyPath))
    , m_record(record)
    , m_session(record)
    , m_displayOrder(game::buildCaseDisplayOrder(pickIndex))
{
    setWindowTitle(QStringLiteral("Прохождение кейса — %1").arg(record.title));
    resize(900, 720);

    auto *outerLayout = new QVBoxLayout(this);
    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    outerLayout->addWidget(scrollArea);

    auto *content = new QWidget(scrollArea);
    auto *layout = new QVBoxLayout(content);

    m_headerLabel = new QLabel(content);
    m_headerLabel->setTextFormat(Qt::RichText);
    m_headerLabel->setWordWrap(true);
    m_headerLabel->setText(QStringLiteral(
                "<b>%1</b><br>Тема: %2<br>Сложность: %3").arg(record.title.toHtmlEscaped(),
                 record.theme.toHtmlEscaped(),
                 QString::number(record.difficulty)));
    layout->addWidget(m_headerLabel);

    m_situationLabel = new QLabel(content);
    m_situationLabel->setTextFormat(Qt::RichText);
    m_situationLabel->setWordWrap(true);
    m_situationLabel->setText(QStringLiteral("<b>Ситуация:</b><br>%1").arg(record.situation.toHtmlEscaped()));
    layout->addWidget(m_situationLabel);

    m_stageBox = new QGroupBox(QStringLiteral("Этап"), content);
    auto *stageLayout = new QVBoxLayout(m_stageBox);
    m_stageLabel = new QLabel(m_stageBox);
    m_stageLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    stageLayout->addWidget(m_stageLabel);

    m_stageText = new QLabel(m_stageBox);
    m_stageText->setWordWrap(true);
    stageLayout->addWidget(m_stageText);

    for (int index = 0; index < 3; ++index) {
        auto *option = new QRadioButton(m_stageBox);
        m_options[static_cast<std::size_t>(index)] = option;
        stageLayout->addWidget(option);
    }

    m_answerButton = new QPushButton(QStringLiteral("Ответить"), m_stageBox);
    stageLayout->addWidget(m_answerButton);
    layout->addWidget(m_stageBox);

    m_feedbackBox = new QGroupBox(QStringLiteral("Результат выбора"), content);
    auto *feedbackLayout = new QVBoxLayout(m_feedbackBox);
    m_pointsLabel = new QLabel(m_feedbackBox);
    m_pointsLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    m_consequenceLabel = new QLabel(m_feedbackBox);
    m_consequenceLabel->setWordWrap(true);
    m_explanationLabel = new QLabel(m_feedbackBox);
    m_explanationLabel->setWordWrap(true);
    feedbackLayout->addWidget(m_pointsLabel);
    feedbackLayout->addWidget(m_consequenceLabel);
    feedbackLayout->addWidget(m_explanationLabel);
    m_feedbackBox->setVisible(false);
    layout->addWidget(m_feedbackBox);

    m_summaryBox = new QGroupBox(QStringLiteral("Итог прохождения"), content);
    auto *summaryLayout = new QVBoxLayout(m_summaryBox);
    m_summaryLabel = new QLabel(m_summaryBox);
    m_summaryLabel->setTextFormat(Qt::RichText);
    m_summaryLabel->setWordWrap(true);
    summaryLayout->addWidget(m_summaryLabel);
    m_summaryBox->setVisible(false);
    layout->addWidget(m_summaryBox);

    m_statusLabel = new QLabel(content);
    m_statusLabel->setWordWrap(true);
    layout->addWidget(m_statusLabel);

    scrollArea->setWidget(content);

    auto *buttonLayout = new QHBoxLayout;
    m_cancelButton = new QPushButton(QStringLiteral("Отменить прохождение"), this);
    m_actionButton = new QPushButton(QStringLiteral("Далее"), this);
    m_closeButton = new QPushButton(QStringLiteral("Закрыть"), this);
    m_actionButton->setVisible(false);
    m_closeButton->setVisible(false);
    buttonLayout->addWidget(m_cancelButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_actionButton);
    buttonLayout->addWidget(m_closeButton);
    outerLayout->addLayout(buttonLayout);

    connect(m_answerButton, &QPushButton::clicked, this, &GameDialog::selectAnswer);
    connect(m_actionButton, &QPushButton::clicked, this, &GameDialog::nextStep);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_closeButton, &QPushButton::clicked, this, &GameDialog::closeSaved);

    renderStage();
}

bool GameDialog::saved() const{
    return m_saved;
}

void GameDialog::reject(){
    if (m_saved) {
        QDialog::accept();
        return;
    }
    QDialog::reject();
}

std::array<quint8, 3> GameDialog::displayOrderForStage(int stageIndex) const{
    if (stageIndex < 0 || stageIndex >= static_cast<int>(m_displayOrder.size())) {
        return {0, 1, 2};
    }
    return m_displayOrder[static_cast<std::size_t>(stageIndex)];
}

void GameDialog::renderStage(){
    const int stageIndex = m_session.currentStageIndex();
    const game::Stage &stage = m_record.stages[static_cast<quint8>(stageIndex)];
    const auto displayOrder = displayOrderForStage(stageIndex);

    m_stageLabel->setText(QStringLiteral("Этап %1 из %2").arg(QString::number(stageIndex + 1),
                               QString::number(m_session.stageCount())));
    m_stageText->setText(stage.text);

    for (int index = 0; index < 3; ++index) {
        QRadioButton *option = m_options[static_cast<std::size_t>(index)];
        const quint8 originalIndex = displayOrder[static_cast<std::size_t>(index)];
        option->setText(stage.options[originalIndex].text);
        option->setChecked(false);
        option->setEnabled(true);
    }

    m_answerButton->setEnabled(true);
    m_feedbackBox->setVisible(false);
    m_summaryBox->setVisible(false);
    m_actionButton->setVisible(false);
    m_cancelButton->setVisible(true);
    m_cancelButton->setText(QStringLiteral("Отменить прохождение"));
    m_closeButton->setVisible(false);
    setStatus(QString());
}

void GameDialog::selectAnswer(){
    int displayedIndex = -1;
    for (int index = 0; index < 3; ++index) {
        if (m_options[static_cast<std::size_t>(index)]->isChecked()) {
            displayedIndex = index;
            break;
        }
    }
    if (displayedIndex < 0) {
        setStatus(QStringLiteral("Выберите один из трёх вариантов ответа."), true);
        return;
    }

    const auto displayOrder = displayOrderForStage(m_session.currentStageIndex());
    const int originalIndex = static_cast<int>(
                displayOrder[static_cast<std::size_t>(displayedIndex)]);

    game::GameAnswer answer;
    QString error;
    if (!m_session.selectOption(originalIndex, &answer, &error)) {
        setStatus(error, true);
        QMessageBox::warning(this, QStringLiteral("Прохождение кейса"), error);
        return;
    }

    for (QRadioButton *option : m_options) {
        option->setEnabled(false);
    }
    m_answerButton->setEnabled(false);
    showFeedback(answer);

    if (m_session.isFinished()) {
        m_actionButton->setText(QStringLiteral("Показать итог"));
        setStatus(QStringLiteral("Все этапы пройдены. Нажмите «Показать итог»."));
    } else {
        m_actionButton->setText(QStringLiteral("Далее"));
        setStatus(QStringLiteral("Ответ принят. Нажмите «Далее», чтобы перейти к следующему этапу."));
    }
    m_actionButton->setVisible(true);
}

void GameDialog::nextStep(){
    if (m_saved && m_historySaved) {
        accept();
        return;
    }
    if (m_session.isFinished()) {
        showSummaryAndSave();
        return;
    }

    QString error;
    if (!m_session.advance(&error)) {
        setStatus(error, true);
        QMessageBox::warning(this, QStringLiteral("Прохождение кейса"), error);
        return;
    }
    renderStage();
}

void GameDialog::showFeedback(const game::GameAnswer &answer){
    m_pointsLabel->setText(QStringLiteral("Баллы: %1").arg(pointsText(answer.points)));
    m_consequenceLabel->setText(QStringLiteral("Последствие: %1").arg(answer.consequence));
    m_explanationLabel->setText(QStringLiteral("Объяснение: %1").arg(answer.explanation));
    m_feedbackBox->setVisible(true);
}

QString GameDialog::buildSummaryText(bool historySaved, const QString &historyError) const{
    QString summary = QStringLiteral(
                "Баллы: <b>%1</b> из <b>%2</b><br>"
                "Процент: <b>%3%</b><br>"
                "Попыток: <b>%4</b><br>"
                "Лучший процент: <b>%5%</b><br>"
                "Признак завершения: <b>да</b>")
            .arg(static_cast<qlonglong>(m_result.score))
            .arg(static_cast<qlonglong>(m_result.maximum))
            .arg(m_result.percent)
            .arg(m_result.progress.attempts)
            .arg(m_result.progress.bestPercent);

    if (historySaved) {
        summary += QStringLiteral("<br><b>Результат сохранён.</b><br><b>Запись истории сохранена.</b>");
    } else {
        summary += QStringLiteral("<br><b>Результат сохранён.</b><br><b>Запись истории не сохранена.</b>");
        if (!historyError.isEmpty()) {
            summary += QStringLiteral("<br>%1").arg(historyError.toHtmlEscaped());
        }
    }
    if (!m_progressWarning.isEmpty()) {
        summary += QStringLiteral("<br><b>Предупреждение:</b> %1").arg(m_progressWarning.toHtmlEscaped());
    }
    if (historySaved && !m_historyWarning.isEmpty()) {
        summary += QStringLiteral("<br><b>Предупреждение истории:</b> %1").arg(m_historyWarning.toHtmlEscaped());
    }
    return summary;
}

bool GameDialog::saveHistory(QString *error){
    if (!m_resultReady) {
        if (error) {
            *error = QStringLiteral("результат прохождения не готов");
        }
        return false;
    }
    game::AttemptHistoryStore historyStore(m_historyPath, m_dataKey);
    return historyStore.append(m_attemptRecord, error);
}

void GameDialog::showSummaryAndSave(){
    if (!m_resultReady) {
        game::GameResult result;
        if (!m_session.buildResult(m_record.progress, &result)) {
            const QString message = result.message.isEmpty()
                    ? QStringLiteral("Не удалось рассчитать результат прохождения.")
                    : result.message;
            m_summaryLabel->setText(QStringLiteral("<b>Результат не сохранён.</b><br>%1").arg(message.toHtmlEscaped()));
            m_summaryBox->setVisible(true);
            m_actionButton->setVisible(false);
            m_cancelButton->setText(QStringLiteral("Закрыть"));
            setStatus(message, true);
            QMessageBox::warning(this, QStringLiteral("Прохождение кейса"), message);
            return;
        }

        game::CaseStore store(m_casesPath, m_dataKey);
        QString progressError;
        const bool progressSaved = store.updateProgress(m_record.key, result.progress, &progressError);
        if (!progressSaved) {
            const QString message = QStringLiteral("Не удалось сохранить результат прохождения. Попробуйте ещё раз.");
            QString summary = QStringLiteral(
                        "Баллы: <b>%1</b> из <b>%2</b><br>"
                        "Процент: <b>%3%</b><br>"
                        "Попыток: <b>%4</b><br>"
                        "Лучший процент: <b>%5%</b><br>"
                        "Признак завершения: <b>да</b>")
                    .arg(static_cast<qlonglong>(result.score))
                    .arg(static_cast<qlonglong>(result.maximum))
                    .arg(result.percent)
                    .arg(result.progress.attempts)
                    .arg(result.progress.bestPercent);
            summary += QStringLiteral("<br><b>Результат не сохранён.</b><br>%1")
                    .arg(message.toHtmlEscaped());
            m_summaryLabel->setText(summary);
            m_summaryBox->setVisible(true);
            m_actionButton->setText(QStringLiteral("Повторить сохранение"));
            m_actionButton->setVisible(true);
            m_cancelButton->setText(QStringLiteral("Закрыть"));
            setStatus(message, true);
            return;
        }

        m_saved = true;
        m_resultReady = true;
        m_result = result;
        m_progressWarning = progressError;
        m_attemptRecord = game::AttemptHistoryStore::buildRecord(
                    m_record,
                    m_result,
                    game::AttemptHistoryStore::makeAttemptId(),
                    QDateTime::currentDateTime());
    }

    if (!m_historySaved) {
        QString historyError;
        m_historySaved = saveHistory(&historyError);
        if (!m_historySaved) {
            const QString message = QStringLiteral("Результат прохождения сохранён, но запись в историю не сохранена. Попробуйте ещё раз.");
            m_summaryLabel->setText(buildSummaryText(false, QString()));
            m_summaryBox->setVisible(true);
            m_actionButton->setText(QStringLiteral("Повторить сохранение истории"));
            m_actionButton->setVisible(true);
            m_cancelButton->setVisible(false);
            m_closeButton->setText(QStringLiteral("Закрыть без записи истории"));
            m_closeButton->setVisible(true);
            setStatus(message, true);
            return;
        }
        m_historyWarning = historyError;
    }

    m_summaryLabel->setText(buildSummaryText(true));
    m_summaryBox->setVisible(true);
    m_actionButton->setVisible(false);
    m_cancelButton->setVisible(false);
    m_closeButton->setText(QStringLiteral("Закрыть"));
    m_closeButton->setVisible(true);
    QString status = QStringLiteral("Результат прохождения и история сохранены.");
    QString warning = m_progressWarning;
    if (!m_historyWarning.isEmpty()) {
        warning = warning.isEmpty() ? m_historyWarning : warning + QStringLiteral("; ") + m_historyWarning;
    }
    if (!warning.isEmpty()) {
        status += QStringLiteral(" Предупреждение: %1").arg(warning);
    }
    setStatus(status, !warning.isEmpty());
}

void GameDialog::closeSaved()
{
    if (m_saved) {
        accept();
        return;
    }
    reject();
}

void GameDialog::setStatus(const QString &message, bool error)
{
    m_statusLabel->setText(message);
    m_statusLabel->setStyleSheet(error ? QStringLiteral("color: #b00020;") : QStringLiteral("color: #006400;"));
}