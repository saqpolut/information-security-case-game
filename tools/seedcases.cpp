#include "seedcases.h"

#include "cases_source_reader.h"
#include "core/validation.h"
#include "storage/builtincasestate.h"
#include "storage/casestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace game {
namespace tools {

namespace {

bool fail(SeedCasesResult *result, const QString &message){
    result->ok = false;
    result->message = message;
    return false;
}

const QStringList &expectedKeys(){
    static const QStringList keys{
        QStringLiteral("CASE-001"),
        QStringLiteral("CASE-002"),
        QStringLiteral("CASE-003"),
        QStringLiteral("CASE-004"),
        QStringLiteral("CASE-005"),
    };
    return keys;
}

bool loadReleaseCases(const QString &sourcePath, QVector<CaseRecord> *ordered, QString *error){
    QVector<CaseRecord> parsed;
    if (!loadSourceCases(sourcePath, &parsed, error)) {
        return false;
    }

    ordered->clear();
    ordered->reserve(expectedKeys().size());
    for (const QString &key : expectedKeys()) {
        int matches = 0;
        CaseRecord found;
        for (const CaseRecord &record : parsed) {
            if (keysEqual(record.key, key)) {
                found = record;
                ++matches;
            }
        }
        if (matches != 1) {
            if (error) {
                *error = QStringLiteral("в исходных данных должен быть ровно один кейс %1")
                             .arg(key);
            }
            return false;
        }

        const ValidationResult validation = validateCase(found);
        if (!validation.ok()) {
            if (error) {
                *error = QStringLiteral("%1: %2").arg(key, validation.firstMessage());
            }
            return false;
        }
        ordered->append(found);
    }
    return true;
}

} // namespace

bool isBuiltInCaseKey(const QString &key){
    return BuiltInCaseState::isBuiltInCaseKey(key);
}

QString tombstonesPathForCasesPath(const QString &casesPath){
    return BuiltInCaseState::tombstonesPathForCasesPath(casesPath);
}

bool isBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    return BuiltInCaseState::isDeleted(casesPath, key, dataKey, error);
}

bool markBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    return BuiltInCaseState::markDeleted(casesPath, key, dataKey, error);
}

bool unmarkBuiltInCaseDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    return BuiltInCaseState::unmarkDeleted(casesPath, key, dataKey, error);
}

bool seedCases(const QString &testDirectory, const QString &sourcePath, SeedCasesResult *result){
    if (!result) {
        return false;
    }
    *result = SeedCasesResult();

    const QFileInfo directoryInfo(testDirectory);
    if (!directoryInfo.exists() || !directoryInfo.isDir()) {
        return fail(result, QStringLiteral("тестовая папка не существует: %1").arg(testDirectory));
    }

    const QDir directory(directoryInfo.absoluteFilePath());
    result->credentialsFound = QFileInfo::exists(directory.filePath(QStringLiteral("credentials.bin")));

    QVector<CaseRecord> ordered;
    QString error;
    if (!loadReleaseCases(sourcePath, &ordered, &error)) {
        return fail(result, QStringLiteral("не удалось прочитать исходные кейсы: %1").arg(error));
    }

    const QString targetPath = directory.filePath(QStringLiteral("cases.bin"));
    if (QFileInfo::exists(targetPath)) {
        return fail(result, QStringLiteral("файл cases.bin уже существует; перезапись запрещена"));
    }

    CaseStore store(targetPath);
    if (!store.initializeEmpty(&error)) {
        return fail(result, QStringLiteral("не удалось создать cases.bin: %1").arg(error));
    }

    for (const CaseRecord &record : ordered) {
        if (!store.add(record, &error)) {
            QFile::remove(targetPath);
            return fail(result, QStringLiteral("не удалось добавить %1: %2").arg(record.key, error));
        }
    }

    quint32 count = 0;
    if (!store.countRecords(&count, &error) || count != 5) {
        QFile::remove(targetPath);
        return fail(result, QStringLiteral("после загрузки ожидалось 5 записей, получено %1").arg(count));
    }

    QStringList loadedKeys;
    for (const QString &key : expectedKeys()) {
        CaseRecord found;
        if (!store.findByKey(key, &found, &error)) {
            QFile::remove(targetPath);
            return fail(result, QStringLiteral("после загрузки не найден %1: %2").arg(key, error));
        }
        loadedKeys.append(found.key);
    }

    result->ok = true;
    result->created = true;
    result->addedCount = ordered.size();
    result->loadedKeys = loadedKeys;
    result->message = QStringLiteral("Загружено 5 кейсов в %1. Проверены ключи: %2.").arg(targetPath, loadedKeys.join(QStringLiteral(", ")));
    return true;
}

bool syncBuiltInCases(const QString &casesPath, const QString &sourcePath, const QByteArray *dataKey, SeedCasesResult *result){
    if (!result) {
        return false;
    }
    *result = SeedCasesResult();

    QVector<CaseRecord> ordered;
    QString error;
    if (!loadReleaseCases(sourcePath, &ordered, &error)) {
        return fail(result, QStringLiteral("Не удалось прочитать встроенные учебные кейсы."));
    }

    const QFileInfo info(casesPath);
    CaseStore store(casesPath, dataKey);

    QSet<QString> deletedKeys;{
        const QString tombPath = BuiltInCaseState::tombstonesPathForCasesPath(casesPath);
        if (QFileInfo::exists(tombPath)) {
            for (const QString &k : expectedKeys()) {
                QString probeErr;
                const bool del = BuiltInCaseState::isDeleted(casesPath, k, dataKey, &probeErr);
                if (!probeErr.isEmpty()) {
                    return fail(result, QStringLiteral("Не удалось проверить отметки удалённых учебных кейсов."));
                }
                if (del) deletedKeys.insert(k);
            }
        }
    }

    if (!info.exists()) {
        if (!store.initializeEmpty(&error)) {
            return fail(result, QStringLiteral("Не удалось подготовить базу учебных кейсов."));
        }
        int added = 0;
        QStringList loaded;
        for (const CaseRecord &record : ordered) {
            if (deletedKeys.contains(normalizeKey(record.key))) {
                continue;
            }
            QString addError;
            if (!store.add(record, &addError)) {
                QFile::remove(casesPath);
                return fail(result, QStringLiteral("Не удалось подготовить базу учебных кейсов."));
            }
            ++added;
            loaded.append(record.key);
        }
        result->ok = true;
        result->created = true;
        result->addedCount = added;
        result->loadedKeys = loaded;
        result->message = QStringLiteral("Подготовлены встроенные учебные кейсы.");
        return true;
    }

    for (const CaseRecord &record : ordered) {
        const QString normalizedKey = normalizeKey(record.key);
        if (deletedKeys.contains(normalizedKey)) {
            continue;
        }

        bool exists = false;
        QString scanError;
        const bool scanned = store.forEachRecord([&](const CaseRecord &r, quint32) {
            if (keysEqual(r.key, record.key)) {
                exists = true;
                return false;
            }
            return true;
        }, &scanError);
        if (!scanned) {
            return fail(result, QStringLiteral("Не удалось проверить базу учебных кейсов."));
        }
        if (exists) {
            continue;
        }

        QString addError;
        if (!store.add(record, &addError)) {
            CaseRecord after;
            QString afterError;
            if (store.findByKey(record.key, &after, &afterError)) {
                continue;
            }
            return fail(result, QStringLiteral("Не удалось добавить недостающие учебные кейсы."));
        }
        result->addedCount += 1;
        result->loadedKeys.append(record.key);
    }

    result->ok = true;
    result->message = result->addedCount > 0
            ? QStringLiteral("Добавлены недостающие учебные кейсы.")
            : QStringLiteral("База учебных кейсов уже готова.");
    return true;
}

} // namespace tools
} // namespace game