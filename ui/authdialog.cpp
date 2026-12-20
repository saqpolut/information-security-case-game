#include "authdialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QVBoxLayout>

AuthDialog::AuthDialog(game::AuthFlow *flow, QWidget *parent)
    : QDialog(parent)
    , m_flow(flow)
    , m_passwordEdit(new QLineEdit(this)){
    const bool setup = m_flow && m_flow->stage() == game::AuthStage::Setup;

    setWindowTitle(QStringLiteral("Тренажёр по информационной безопасности — %1")
                   .arg(setup ? QStringLiteral("создание пароля") : QStringLiteral("вход")));

    auto *layout = new QVBoxLayout(this);
    auto *hint = new QLabel(setup
                            ? QStringLiteral("Тренажёр по информационной безопасности.\nСоздайте пароль и подтвердите его.")
                            : QStringLiteral("Тренажёр по информационной безопасности.\nВведите пароль для входа."), this);
    layout->addWidget(hint);

    auto *form = new QFormLayout;
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("Пароль:"), m_passwordEdit);

    if (setup) {
        m_confirmationEdit = new QLineEdit(this);
        m_confirmationEdit->setEchoMode(QLineEdit::Password);
        form->addRow(QStringLiteral("Подтверждение:"), m_confirmationEdit);
    }
    layout->addLayout(form);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &AuthDialog::trySubmit);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void AuthDialog::trySubmit(){
    if (!m_flow) {
        reject();
        return;
    }

    const QString confirmation = m_confirmationEdit ? m_confirmationEdit->text() : QString();
    QString message;
    QString error;
    if (m_flow->submit(m_passwordEdit->text(), confirmation, &message, &error)) {
        accept();
        return;
    }

    m_passwordEdit->clear();
    if (m_confirmationEdit) {
        m_confirmationEdit->clear();
    }
    QMessageBox::warning(this, windowTitle(), message.isEmpty() ? error : message);
}
