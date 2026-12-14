#ifndef AUTH_AUTHFLOW_H
#define AUTH_AUTHFLOW_H

#include "auth/credentials.h"
#include "security/sensitivebytes.h"

#include <QByteArray>
#include <QString>

namespace game{
enum class AuthStage{
    Setup,
    Login,
    Ready,
    Cancelled,
    Error
};

class AuthFlow{
public:
    explicit AuthFlow(QString credentialsPath = Credentials::defaultPath());

    AuthStage stage() const;
    const Credentials &credentials() const;

    bool start(QString *error = nullptr);

    bool submit(const QString &password, const QString &confirmation, QString *message = nullptr, QString *error = nullptr);

    const QByteArray &dataKey() const;
    SensitiveBytes takeDataKey();
    void clearSensitiveData();

    void cancel();

private:
    Credentials m_credentials;
    AuthStage m_stage = AuthStage::Error;
    SensitiveBytes m_dataKey;
};

} // namespace game

#endif // AUTH_AUTHFLOW_H