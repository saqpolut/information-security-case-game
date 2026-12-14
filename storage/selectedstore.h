#ifndef STORAGE_SELECTEDSTORE_H
#define STORAGE_SELECTEDSTORE_H

#include <QString>

#include "casestore.h"

namespace game{

class SelectedStore{
public:
    static QString defaultPath();

    SelectedStore(QString primaryPath = CaseStore::defaultPath(), QString selectedPath = defaultPath(), const QByteArray *dataKey = nullptr);
    SelectedStore(QString, QString, QByteArray &&) = delete;

    QString primaryPath() const;
    QString selectedPath() const;
    bool hasDataKey() const;

    bool rebuild(QString *error = nullptr) const;
    bool validateStructure(QString *error = nullptr) const;
    bool countRecords(quint32 *count, QString *error = nullptr) const;

private:
    QString m_primaryPath;
    QString m_selectedPath;
    const QByteArray *m_dataKey = nullptr;
};
} // namespace game

#endif // STORAGE_SELECTEDSTORE_H