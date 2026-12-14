#ifndef UI_CASEADDDIALOG_H
#define UI_CASEADDDIALOG_H

#include "ui/caseeditor.h"

#include <QDialog>
#include <QStringList>
#include <QVector>

class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

class CaseAddDialog : public QDialog{
    Q_OBJECT

public:
    explicit CaseAddDialog(game::CaseEditor *editor, QWidget *parent = nullptr);
    CaseAddDialog(game::CaseEditor *editor, const game::CaseRecord &record, QWidget *parent = nullptr);

private slots:
    void trySave();

private:
    CaseAddDialog(game::CaseEditor *editor, const game::CaseRecord *record, QWidget *parent);

    game::CaseEditor *m_editor = nullptr;
    bool m_editMode = false;
    QString m_editKey;
    QString m_dialogTitle;
    QLineEdit *m_titleEdit = nullptr;
    QLineEdit *m_themeEdit = nullptr;
    QComboBox *m_difficultyBox = nullptr;
    QPlainTextEdit *m_situationEdit = nullptr;

    QStringList m_stageTexts;
    QVector<QLineEdit *> m_stageTextEdits;
    QVector<QLineEdit *> m_optionTextEdits;
    QVector<QSpinBox *> m_pointEdits;
    QVector<QPlainTextEdit *> m_consequenceEdits;
    QVector<QPlainTextEdit *> m_explanationEdits;
};

#endif // UI_CASEADDDIALOG_H