#ifndef UI_AUTHDIALOG_H
#define UI_AUTHDIALOG_H

#include "auth/authflow.h"

#include <QDialog>

class QDialogButtonBox;
class QLineEdit;

class AuthDialog : public QDialog{
    Q_OBJECT

public:
    explicit AuthDialog(game::AuthFlow *flow, QWidget *parent = nullptr);

private slots:
    void trySubmit();

private:
    game::AuthFlow *m_flow = nullptr;
    QLineEdit *m_passwordEdit = nullptr;
    QLineEdit *m_confirmationEdit = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

#endif // UI_AUTHDIALOG_H
