#ifndef STORAGE_BUILTINCASESTATE_H
#define STORAGE_BUILTINCASESTATE_H

#include <QByteArray>
#include <QString>

namespace game{

class BuiltInCaseState{
public:
    static bool isBuiltInCaseKey(const QString &key);
    static QString tombstonesPathForCasesPath(const QString &casesPath);

    static bool markDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);
    static bool unmarkDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);
    static bool isDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);
};
} // namespace game

#endif // STORAGE_BUILTINCASESTATE_H