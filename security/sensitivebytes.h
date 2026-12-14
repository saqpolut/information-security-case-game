#ifndef SECURITY_SENSITIVEBYTES_H
#define SECURITY_SENSITIVEBYTES_H

#include "security/dataprotection.h"

#include <QByteArray>

namespace game{

class SensitiveBytes{
public:
    SensitiveBytes() = default;
    explicit SensitiveBytes(const QByteArray &data) : m_data(data.constData(), data.size()){}
    ~SensitiveBytes(){
        clear();
    }

    SensitiveBytes(const SensitiveBytes &) = delete;
    SensitiveBytes &operator=(const SensitiveBytes &) = delete;

    SensitiveBytes(SensitiveBytes &&other) noexcept : m_data(std::move(other.m_data)){
        other.m_data.clear();
        other.m_data.squeeze();
    }
    SensitiveBytes &operator=(SensitiveBytes &&other) noexcept{
        if (this != &other){
            clear();
            m_data = std::move(other.m_data);
            other.m_data.clear();
            other.m_data.squeeze();
        }
        return *this;
    }

    void set(const QByteArray &data){
        clear();
        m_data = QByteArray(data.constData(), data.size());
    }

    void clear(){
        if (!m_data.isEmpty()){
            DataProtection::clearBytes(&m_data);
        }
        m_data.clear();
        m_data.squeeze();
    }

    const QByteArray &bytes() const{
        return m_data;
    }
    bool isEmpty() const{
        return m_data.isEmpty();
    }

private:
    QByteArray m_data;
};

} // namespace game

#endif // SECURITY_SENSITIVEBYTES_H
