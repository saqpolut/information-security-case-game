#include "caseadddialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

CaseAddDialog::CaseAddDialog(game::CaseEditor *editor, QWidget *parent) : CaseAddDialog(editor, nullptr, parent){}

CaseAddDialog::CaseAddDialog(game::CaseEditor *editor, const game::CaseRecord &record, QWidget *parent) : CaseAddDialog(editor, &record, parent){}

CaseAddDialog::CaseAddDialog(game::CaseEditor *editor, const game::CaseRecord *record, QWidget *parent)
    : QDialog(parent)
    , m_editor(editor)
    , m_editMode(record != nullptr)
    , m_editKey(record ? record->key : QString())
    , m_titleEdit(new QLineEdit(this))
    , m_themeEdit(new QLineEdit(this))
    , m_difficultyBox(new QComboBox(this))
    , m_situationEdit(new QPlainTextEdit(this))
{
    m_dialogTitle = m_editMode ? QStringLiteral("Изменение кейса") : QStringLiteral("Добавление кейса");
    setWindowTitle(m_dialogTitle);
    resize(900, 700);

    auto *outerLayout = new QVBoxLayout(this);
    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    outerLayout->addWidget(scrollArea);

    auto *content = new QWidget(scrollArea);
    auto *layout = new QVBoxLayout(content);

    auto *formBox = new QGroupBox(QStringLiteral("Данные кейса"), content);
    auto *form = new QFormLayout(formBox);
    form->addRow(QStringLiteral("Название:"), m_titleEdit);
    form->addRow(QStringLiteral("Тема:"), m_themeEdit);
    m_difficultyBox->addItems({QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")});
    form->addRow(QStringLiteral("Сложность:"), m_difficultyBox);
    m_situationEdit->setMaximumHeight(90);
    form->addRow(QStringLiteral("Ситуация:"), m_situationEdit);
    layout->addWidget(formBox);

    m_stageTextEdits.reserve(3);
    m_optionTextEdits.reserve(9);
    m_pointEdits.reserve(9);
    m_consequenceEdits.reserve(9);
    m_explanationEdits.reserve(9);

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        auto *stageBox = new QGroupBox(QStringLiteral("Этап %1").arg(stageIndex + 1), content);
        auto *stageLayout = new QVBoxLayout(stageBox);

        auto *stageText = new QLineEdit(stageBox);
        m_stageTextEdits.append(stageText);
        auto *stageForm = new QFormLayout;
        stageForm->addRow(QStringLiteral("Описание этапа:"), stageText);
        stageLayout->addLayout(stageForm);

        for (int optionIndex = 0; optionIndex < 3; ++optionIndex) {
            auto *optionBox = new QGroupBox(QStringLiteral("Вариант %1").arg(optionIndex + 1), stageBox);
            auto *optionForm = new QFormLayout(optionBox);

            auto *optionText = new QLineEdit(optionBox);
            auto *points = new QSpinBox(optionBox);
            points->setRange(-100, 100);
            auto *consequence = new QPlainTextEdit(optionBox);
            consequence->setMaximumHeight(60);
            auto *explanation = new QPlainTextEdit(optionBox);
            explanation->setMaximumHeight(60);

            optionForm->addRow(QStringLiteral("Текст варианта:"), optionText);
            optionForm->addRow(QStringLiteral("Баллы:"), points);
            optionForm->addRow(QStringLiteral("Последствие:"), consequence);
            optionForm->addRow(QStringLiteral("Пояснение:"), explanation);

            m_optionTextEdits.append(optionText);
            m_pointEdits.append(points);
            m_consequenceEdits.append(consequence);
            m_explanationEdits.append(explanation);
            stageLayout->addWidget(optionBox);
        }

        layout->addWidget(stageBox);
    }

    if (record) {
        m_titleEdit->setText(record->title);
        m_themeEdit->setText(record->theme);
        const int difficultyIndex = qBound(1, static_cast<int>(record->difficulty), 3) - 1;
        m_difficultyBox->setCurrentIndex(difficultyIndex);
        m_situationEdit->setPlainText(record->situation);

        for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
            m_stageTextEdits.at(stageIndex)->setText(
                        record->stages[static_cast<quint8>(stageIndex)].text);
            for (int optionIndex = 0; optionIndex < 3; ++optionIndex) {
                const int index = stageIndex * 3 + optionIndex;
                const game::Option &option =
                        record->stages[static_cast<quint8>(stageIndex)].options[static_cast<quint8>(optionIndex)];
                m_optionTextEdits.at(index)->setText(option.text);
                m_pointEdits.at(index)->setValue(option.points);
                m_consequenceEdits.at(index)->setPlainText(option.consequence);
                m_explanationEdits.at(index)->setPlainText(option.explanation);
            }
        }
    }

    scrollArea->setWidget(content);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));

    outerLayout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &CaseAddDialog::trySave);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void CaseAddDialog::trySave(){
    if (!m_editor) {
        reject();
        return;
    }

    QStringList stageTexts;
    stageTexts.reserve(3);
    for (QLineEdit *edit : m_stageTextEdits) {
        stageTexts.append(edit->text());
    }

    QStringList optionTexts;
    optionTexts.reserve(9);
    for (QLineEdit *edit : m_optionTextEdits) {
        optionTexts.append(edit->text());
    }

    QVector<qint16> points;
    points.reserve(9);
    for (QSpinBox *spin : m_pointEdits) {
        points.append(static_cast<qint16>(spin->value()));
    }

    QStringList consequences;
    QStringList explanations;
    consequences.reserve(9);
    explanations.reserve(9);
    for (QPlainTextEdit *edit : m_consequenceEdits) {
        consequences.append(edit->toPlainText());
    }
    for (QPlainTextEdit *edit : m_explanationEdits) {
        explanations.append(edit->toPlainText());
    }

    game::CaseSaveResult result;
    if (m_editMode) {
        result = m_editor->updateCase(
            m_editKey,
            m_titleEdit->text(),
            m_themeEdit->text(),
            m_difficultyBox->currentText().toInt(),
            m_situationEdit->toPlainText(),
            stageTexts,
            optionTexts,
            points,
            consequences,
            explanations);
    } else {
        result = m_editor->addCase(
            m_titleEdit->text(),
            m_themeEdit->text(),
            m_difficultyBox->currentText().toInt(),
            m_situationEdit->toPlainText(),
            stageTexts,
            optionTexts,
            points,
            consequences,
            explanations);
    }

    if (result.ok) {
        accept();
        return;
    }

    QMessageBox::warning(this, m_dialogTitle, result.message);
}