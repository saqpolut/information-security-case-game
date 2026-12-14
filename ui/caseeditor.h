#ifndef UI_CASEEDITOR_H
#define UI_CASEEDITOR_H

#include <QString>
#include <QStringList>
#include <QVector>

#include "core/models.h"
#include "storage/casestore.h"

namespace game {

struct CaseSaveResult{
    bool ok = false;
    QString message;
};

using CaseAddResult = CaseSaveResult;
using CaseUpdateResult = CaseSaveResult;
using CaseRemoveResult = CaseSaveResult;

class CaseEditor{
public:
    explicit CaseEditor(QString casesPath = QString(), const QByteArray *dataKey = nullptr);

    QString casesPath() const;
    CaseAddResult addCase(const QString &title,
                          const QString &theme,
                          int difficulty,
                          const QString &situation,
                          const QStringList &stageTexts,
                          const QStringList &optionTexts,
                          const QVector<qint16> &points,
                          const QStringList &consequences,
                          const QStringList &explanations) const;

    CaseUpdateResult updateCase(const QString &originalKey,
                                const QString &title,
                                const QString &theme,
                                int difficulty,
                                const QString &situation,
                                const QStringList &stageTexts,
                                const QStringList &optionTexts,
                                const QVector<qint16> &points,
                                const QStringList &consequences,
                                const QStringList &explanations) const;

    CaseRemoveResult removeCase(const QString &key) const;

private:
    QString m_casesPath;
    const QByteArray *m_dataKey = nullptr;
};

} // namespace game

#endif // UI_CASEEDITOR_H