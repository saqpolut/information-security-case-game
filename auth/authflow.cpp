#include "authflow.h"
#include "security/dataprotection.h"
#include <utility>

namespace game{

AuthFlow::AuthFlow(QString credentialsPath) : m_credentials(std::move(credentialsPath)){}

AuthStage AuthFlow::stage() const{
    return m_stage;
}

const Credentials &AuthFlow::credentials() const{
    return m_credentials;
}

bool AuthFlow::start(QString *error){
    if (!m_credentials.exists()){
        m_stage = AuthStage::Setup;
        return true;
    }

    if (!m_credentials.validateFile(error)){
        m_stage = AuthStage::Error;
        return false;
    }

    m_stage = AuthStage::Login;
    return true;
}

bool AuthFlow::submit(const QString &password, const QString &confirmation, QString *message, QString *error){
    if (m_stage == AuthStage::Setup){
        QString localError;
        if (!m_credentials.setup(password, confirmation, &localError)){
            if (message){
                *message = localError;
            }
            if (error){
                *error = localError;
            }
            return false;
        }
        QByteArray salt;
        QByteArray verificationKey;
        if (!m_credentials.readKeyMaterial(&salt, &verificationKey, &localError)){
            DataProtection::clearBytes(&salt);
            DataProtection::clearBytes(&verificationKey);
            m_dataKey.clear();
            m_stage = AuthStage::Error;
            if (message) *message = localError;
            if (error) *error = localError;
            return false;
        }
        QByteArray dataKey = DataProtection::deriveDataKey(password, salt, &localError);
        DataProtection::clearBytes(&verificationKey);
        DataProtection::clearBytes(&salt);
        if (dataKey.isEmpty()){
            DataProtection::clearBytes(&dataKey);
            m_dataKey.clear();
            m_stage = AuthStage::Error;
            if (message) *message = localError;
            if (error) *error = localError;
            return false;
        }
        m_dataKey.set(dataKey);
        DataProtection::clearBytes(&dataKey);
        m_stage = AuthStage::Ready;
        return true;
    }

    if (m_stage == AuthStage::Login){
        bool matches = false;
        QString localError;
        QByteArray salt;
        QByteArray verificationKey;
        if (!m_credentials.readKeyMaterial(&salt, &verificationKey, &localError)){
            DataProtection::clearBytes(&salt);
            DataProtection::clearBytes(&verificationKey);
            m_dataKey.clear();
            m_stage = AuthStage::Error;
            if (message) *message = localError;
            if (error) *error = localError;
            return false;
        }
        if (!m_credentials.verifyPassword(password, &matches, &localError)){
            DataProtection::clearBytes(&verificationKey);
            DataProtection::clearBytes(&salt);
            m_dataKey.clear();
            m_stage = AuthStage::Error;
            if (message){
                *message = localError;
            }
            if (error){
                *error = localError;
            }
            return false;
        }
        if (!matches){
            DataProtection::clearBytes(&verificationKey);
            DataProtection::clearBytes(&salt);
            m_dataKey.clear();
            if (message){
                *message = QStringLiteral("Неверный пароль. Попробуйте ещё раз.");
            }
            return false;
        }
        QByteArray dataKey = DataProtection::deriveDataKey(password, salt, &localError);
        DataProtection::clearBytes(&verificationKey);
        DataProtection::clearBytes(&salt);
        if (dataKey.isEmpty()){
            DataProtection::clearBytes(&dataKey);
            m_dataKey.clear();
            m_stage = AuthStage::Error;
            if (message) *message = localError;
            if (error) *error = localError;
            return false;
        }
        m_dataKey.set(dataKey);
        DataProtection::clearBytes(&dataKey);
        m_stage = AuthStage::Ready;
        return true;
    }

    if (message){
        *message = QStringLiteral("Действие авторизации сейчас недоступно.");
    }
    return false;
}

const QByteArray &AuthFlow::dataKey() const{
    return m_dataKey.bytes();
}

SensitiveBytes AuthFlow::takeDataKey(){
    return std::move(m_dataKey);
}

void AuthFlow::clearSensitiveData(){
    m_dataKey.clear();
}

void AuthFlow::cancel(){
    clearSensitiveData();
    m_credentials.cancelSetup();
    m_stage = AuthStage::Cancelled;
}

} // namespace game