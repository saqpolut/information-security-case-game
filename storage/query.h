#ifndef STORAGE_QUERY_H
#define STORAGE_QUERY_H

#include "core/models.h"

#include <QString>

#include <functional>
#include <optional>

namespace game{

enum class CaseStatus{
    NotStarted,
    BelowThreshold,
    Passed
};

struct FilterSpec{
    std::optional<QString> title;
    std::optional<QString> theme;
    std::optional<quint8> difficulty;
    std::optional<CaseStatus> status;
    std::optional<QString> key;
};

enum class SortField{
    None,
    Theme,
    Difficulty,
    BestPercent
};

struct QuerySpec{
    FilterSpec filter;
    SortField sortField = SortField::None;
    bool descending = false;
    int pageNumber = 0;
    int pageSize = 20;
};

using RecordCallback = std::function<bool(const CaseRecord &)>;

bool matchesFilter(const CaseRecord &record, const FilterSpec &filter);
bool streamRecords(const QString &path, const QuerySpec &spec, const RecordCallback &callback, QString *error = nullptr);
bool streamRecords(const QString &path, const QByteArray &dataKey, const QuerySpec &spec, const RecordCallback &callback, QString *error = nullptr);
} // namespace game
#endif // STORAGE_QUERY_H