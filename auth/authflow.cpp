#include "authflow.h"
#include "security/dataprotection.h"
#include <utility>

namespace game{

namespace{

bool constantTimeEquals(const QByteArray &left, const QByteArray &right){
    if (left.size() != right.size()){
        return false;
    }
    unsigned int difference = 0;
    for (int index = 0; index < left.size(); ++index){
        const unsigned int a = static_cast<unsigned char>(left.at(index));
        const unsigned int b = static_cast<unsigned char>(right.at(index));
        difference |= a ^ b;
    }
    return difference == 0;
}

void setAuthError(AuthStage *stage, SensitiveBytes *dataKey, const QString &localError, QString *message, QString *error){
    dataKey->clear();
    *stage = AuthStage::Error;
    if (message){
        *message = localError;
    }
    if (error){
        *error = localError;
    }
}
} // namespace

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

        SensitiveBytes salt;
        QByteArray saltBytes;
        QByteArray storedKeyBytes;
        if (!m_credentials.readKeyMaterial(&saltBytes, &storedKeyBytes, &localError)){
            DataProtection::clearBytes(&saltBytes);
            DataProtection::clearBytes(&storedKeyBytes);
            setAuthError(&m_stage, &m_dataKey, localError, message, error);
            return false;
        }
        salt.set(saltBytes);
        DataProtection::clearBytes(&saltBytes);
        DataProtection::clearBytes(&storedKeyBytes);

        QByteArray dataKeyBytes = DataProtection::deriveDataKey(password, salt.bytes(), &localError);
        SensitiveBytes dataKey;
        dataKey.set(dataKeyBytes);
        DataProtection::clearBytes(&dataKeyBytes);
        if (dataKey.isEmpty()){
            setAuthError(&m_stage, &m_dataKey, localError, message, error);
            return false;
        }
        m_dataKey = std::move(dataKey);
        m_stage = AuthStage::Ready;
        return true;
    }

    if (m_stage == AuthStage::Login){
        QString localError;
        SensitiveBytes salt;
        SensitiveBytes storedKey;
        QByteArray saltBytes;
        QByteArray storedKeyBytes;
        if (!m_credentials.readKeyMaterial(&saltBytes, &storedKeyBytes, &localError)){
            DataProtection::clearBytes(&saltBytes);
            DataProtection::clearBytes(&storedKeyBytes);
            setAuthError(&m_stage, &m_dataKey, localError, message, error);
            return false;
        }
        salt.set(saltBytes);
        storedKey.set(storedKeyBytes);
        DataProtection::clearBytes(&saltBytes);
        DataProtection::clearBytes(&storedKeyBytes);

        SensitiveBytes candidateKey;
        QByteArray candidateBytes = derivePasswordKey(password, salt.bytes(), &localError);
        candidateKey.set(candidateBytes);
        DataProtection::clearBytes(&candidateBytes);
        if (candidateKey.isEmpty()){
            setAuthError(&m_stage, &m_dataKey, localError, message, error);
            return false;
        }
        if (!constantTimeEquals(candidateKey.bytes(), storedKey.bytes())){
            m_dataKey.clear();
            if (message){
                *message = QStringLiteral("Неверный пароль. Попробуйте ещё раз.");
            }
            return false;
        }

        QByteArray dataKeyBytes = DataProtection::deriveDataKey(password, salt.bytes(), &localError);
        SensitiveBytes dataKey;
        dataKey.set(dataKeyBytes);
        DataProtection::clearBytes(&dataKeyBytes);
        if (dataKey.isEmpty()){
            setAuthError(&m_stage, &m_dataKey, localError, message, error);
            return false;
        }
        m_dataKey = std::move(dataKey);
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
    m_stage = AuthStage::Cancelled;
}
} // namespace game