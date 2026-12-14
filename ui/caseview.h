#ifndef UI_CASEVIEW_H
#define UI_CASEVIEW_H

#include "core/models.h"
#include "storage/casestore.h"
#include "storage/query.h"

#include <QVector>
#include <QStringList>

namespace game {

enum class CaseRequestStatus {
    Ok,
    NotFound,
    Error
};

struct CaseRequestResult {
    CaseRequestStatus status = CaseRequestStatus::Error;
    QVector<CaseRecord> records;
    QString message;
};

class CaseView{
public:
    explicit CaseView(QString casesPath = QString(), const QByteArray *dataKey = nullptr);

    QString casesPath() const;

    CaseRequestResult listPage(int pageNumber, int pageSize = CaseStore::defaultPageSize) const;
    CaseRequestResult query(const QuerySpec &spec) const;
    CaseRequestResult find(const QString &key) const;
    QStringList distinctThemes(QString *error = nullptr) const;
    static QStringList row(const CaseRecord &record);

private:
    CaseStore m_store;
    const QByteArray *m_dataKey = nullptr;
};

} // namespace game

#endif // UI_CASEVIEW_H
