#include "query.h"

#include "casestore.h"
#include "core/validation.h"

#include <algorithm>

namespace game{

namespace{

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

int sign(int value){
    if (value < 0){
        return -1;
    }
    if (value > 0){
        return 1;
    }
    return 0;
}

int compareField(const CaseRecord &a, const CaseRecord &b, SortField field){
    switch (field){
    case SortField::Theme:
        return sign(QString::compare(a.theme, b.theme, Qt::CaseSensitive));
    case SortField::Difficulty:
        return sign(int(a.difficulty) - int(b.difficulty));
    case SortField::BestPercent:
        return sign(int(a.progress.bestPercent) - int(b.progress.bestPercent));
    case SortField::None:
        return 0;
    }
    return 0;
}

bool recordLessThan(const CaseRecord &a, const CaseRecord &b, const QuerySpec &spec){
    const int fieldComparison = compareField(a, b, spec.sortField);
    if (fieldComparison != 0){
        return spec.descending ? fieldComparison > 0 : fieldComparison < 0;
    }
    return QString::compare(a.key, b.key, Qt::CaseSensitive) < 0;
}

bool isKeyLookupOnly(const QuerySpec &spec){
    return spec.filter.key.has_value()
           && !spec.filter.title.has_value()
           && !spec.filter.theme.has_value()
           && !spec.filter.difficulty.has_value()
           && !spec.filter.status.has_value()
           && spec.sortField == SortField::None
           && spec.pageNumber == 0
           && spec.pageSize == 1;
}

bool streamKeyLookup(const QString &path, const QByteArray &dataKey, const QuerySpec &spec, const RecordCallback &callback, QString *error){
    CaseStore store(path, &dataKey);
    const QString wanted = normalizeKey(*spec.filter.key);
    bool found = false;
    const bool ok = store.forEachRecord([&](const CaseRecord &record, quint32){
        if (keysEqual(record.key, wanted)){
            found = true;
            callback(record);
            return false;
        }
        return true;
    }, error);
    if (!ok){
        return false;
    }
    (void)found;
    return true;
}

} // namespace

bool matchesFilter(const CaseRecord &record, const FilterSpec &filter){
    if (filter.title){
        const QString needle = filter.title->trimmed();
        if (!needle.isEmpty() && !record.title.contains(needle, Qt::CaseInsensitive)){
            return false;
        }
    }
    if (filter.theme && record.theme != *filter.theme){
        return false;
    }
    if (filter.difficulty && record.difficulty != *filter.difficulty){
        return false;
    }
    if (filter.key && !keysEqual(record.key, *filter.key)){
        return false;
    }
    if (filter.status){
        switch (*filter.status){
        case CaseStatus::NotStarted:
            return record.progress.attempts == 0;
        case CaseStatus::BelowThreshold:
            return record.progress.attempts > 0 && record.progress.bestPercent < 60;
        case CaseStatus::Passed:
            return record.progress.attempts > 0 && record.progress.bestPercent >= 60;
        }
    }
    return true;
}

bool streamRecords(const QString &path, const QuerySpec &spec, const RecordCallback &callback, QString *error){
    return streamRecords(path, QByteArray(), spec, callback, error);
}

bool streamRecords(const QString &path, const QByteArray &dataKey, const QuerySpec &spec, const RecordCallback &callback, QString *error){
    if (isKeyLookupOnly(spec)){
        return streamKeyLookup(path, dataKey, spec, callback, error);
    }

    CaseStore store(path, &dataKey);
    if (!store.validateStructure(error)){
        return false;
    }
    if (spec.pageNumber < 0 || spec.pageSize <= 0){
        return fail(error, QStringLiteral("некорректные параметры страницы"));
    }

    QVector<CaseRecord> matched;
    const bool scanned = store.forEachRecord([&](const CaseRecord &record, quint32){
        if (matchesFilter(record, spec.filter)){
            matched.append(record);
        }
        return true;
    }, error);
    if (!scanned){
        return false;
    }

    if (spec.sortField != SortField::None){
        std::stable_sort(matched.begin(), matched.end(),
                         [&spec](const CaseRecord &a, const CaseRecord &b){
                             return recordLessThan(a, b, spec);
                         });
    }

    const quint64 first = static_cast<quint64>(spec.pageNumber) * static_cast<quint64>(spec.pageSize);
    const quint64 last = first + static_cast<quint64>(spec.pageSize);
    for (quint64 i = 0; i < static_cast<quint64>(matched.size()); ++i){
        if (i < first || i >= last){
            continue;
        }
        if (!callback(matched.at(static_cast<int>(i)))){
            return true;
        }
    }
    return true;
}
} // namespace game