#include "caseview.h"

#include "core/validation.h"

#include <QSet>

#include <algorithm>
#include <utility>

namespace game {

CaseView::CaseView(QString casesPath, const QByteArray *dataKey)
    : m_store(casesPath.isEmpty() ? CaseStore::defaultPath() : std::move(casesPath), dataKey)
    , m_dataKey(dataKey){
}

QString CaseView::casesPath() const{
    return m_store.filePath();
}

CaseRequestResult CaseView::listPage(int pageNumber, int pageSize) const{
    CaseRequestResult result;

    if (!m_store.exists()) {
        result.message = QStringLiteral("Пока нет кейсов.");
        return result;
    }

    QString error;
    if (!m_store.listPage(pageNumber, pageSize, &result.records, &error)) {
        result.message = QStringLiteral("Не удалось загрузить кейсы. Попробуйте ещё раз.");
        return result;
    }

    result.status = CaseRequestStatus::Ok;
    return result;
}

CaseRequestResult CaseView::query(const QuerySpec &spec) const{
    CaseRequestResult result;

    if (!m_store.exists()) {
        result.message = QStringLiteral("Пока нет кейсов.");
        return result;
    }

    QString error;
    const bool ok = streamRecords(m_store.filePath(),  (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), spec,
                                  [&result](const CaseRecord &record) {
                                      result.records.append(record);
                                      return true;
                                  },
                                  &error);
    if (!ok) {
        result.records.clear();
        result.message = QStringLiteral("Не удалось загрузить кейсы. Попробуйте ещё раз.");
        return result;
    }

    result.status = CaseRequestStatus::Ok;
    return result;
}

CaseRequestResult CaseView::find(const QString &key) const{
    CaseRequestResult result;

    if (!m_store.exists()) {
        result.message = QStringLiteral("Пока нет кейсов.");
        return result;
    }

    const QString normalized = normalizeKey(key);
    if (!isValidKeyFormat(normalized)) {
        result.status = CaseRequestStatus::NotFound;
        result.message = QStringLiteral("Кейс не найден.");
        return result;
    }

    QuerySpec spec;
    spec.filter.theme = normalized;
    spec.sortField = SortField::None;
    spec.pageNumber = 0;
    spec.pageSize = 1;

    QString error;
    const bool ok = streamRecords(m_store.filePath(),  (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), spec,
                                  [&result](const CaseRecord &record) {
                                      result.records.append(record);
                                      return false;
                                  },
                                  &error);
    if (!ok) {
        result.status = CaseRequestStatus::Error;
        result.message = QStringLiteral("Не удалось загрузить кейсы. Попробуйте ещё раз.");
        return result;
    }

    if (result.records.isEmpty()) {
        result.status = CaseRequestStatus::NotFound;
        result.message = QStringLiteral("Кейс не найден.");
        return result;
    }

    result.status = CaseRequestStatus::Ok;
    return result;
}

QStringList CaseView::distinctThemes(QString *error) const{
    QStringList themes;
    if (!m_store.exists()) {
        if (error) {
            error->clear();
        }
        return themes;
    }

    QSet<QString> seen;
    QString localError;
    const bool ok = streamRecords(m_store.filePath(),  (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), QuerySpec(),
                                  [&themes, &seen](const CaseRecord &record) {
                                      const QString theme = record.theme.trimmed();
                                      if (theme.isEmpty()) {
                                          return true;
                                      }
                                      const QString key = theme.toCaseFolded();
                                      if (seen.contains(key)) {
                                          return true;
                                      }
                                      seen.insert(key);
                                      themes.append(theme);
                                      return true;
                                  },
                                  &localError);
    if (!ok) {
        if (error) {
            *error = localError.isEmpty()
                     ? QStringLiteral("Не удалось загрузить список тем. Попробуйте ещё раз.")
                     : localError;
        }
        return {};
    }

    std::sort(themes.begin(), themes.end(), [](const QString &left, const QString &right) {
        return QString::localeAwareCompare(left.toCaseFolded(), right.toCaseFolded()) < 0;
    });

    if (error) {
        error->clear();
    }
    return themes;
}

QStringList CaseView::row(const CaseRecord &record){
    const QString progress = QStringLiteral(
                "Попытки: %1\n"
                "Последний счёт: %2\n"
                "Лучший процент: %3%\n"
                "Завершён: %4")
            .arg(QString::number(record.progress.attempts))
            .arg(QString::number(record.progress.lastScore))
            .arg(QString::number(record.progress.bestPercent))
            .arg(record.progress.completed == 0
                 ? QStringLiteral("нет")
                 : QStringLiteral("да"));

    return QStringList{
        record.key,
        record.title,
        record.theme,
        QString::number(record.difficulty),
        progress
    };
}
} // namespace game