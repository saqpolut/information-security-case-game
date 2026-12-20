#ifndef TOOLS_SEEDCASES_H
#define TOOLS_SEEDCASES_H

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace game {

class CaseStore;
namespace tools {

struct SeedCasesResult {
    bool ok = false;
    bool credentialsFound = false;
    bool created = false;
    int addedCount = 0;
    QString message;
    QStringList loadedKeys;
};

bool seedCases(const QString &testDirectory, const QString &sourcePath, SeedCasesResult *result);
bool syncBuiltInCases(const QString &casesPath, const QString &sourcePath, const QByteArray *dataKey, SeedCasesResult *result);
bool isBuiltInCaseKey(const QString &key);
QString tombstonesPathForCasesPath(const QString &casesPath);
bool markBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);
bool unmarkBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);
bool isBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error = nullptr);

} // namespace tools
} // namespace game

#endif // TOOLS_SEEDCASES_H