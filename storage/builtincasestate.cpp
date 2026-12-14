#include "builtincasestate.h"

#include "core/validation.h"
#include "security/dataprotection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>

namespace game{

namespace{

QStringList expectedKeys(){
    static const QStringList keys{
        QStringLiteral("CASE-001"),
        QStringLiteral("CASE-002"),
        QStringLiteral("CASE-003"),
        QStringLiteral("CASE-004"),
        QStringLiteral("CASE-005"),
    };
    return keys;
}

QByteArray tombstoneAad(const QString &path){
    return QByteArray("IBTOMB:") + QFileInfo(path).fileName().toUtf8();
}

bool readTombstones(const QString &path, const QByteArray *dataKey, QSet<QString> *keys, QString *error){
    keys->clear();
    if (!QFileInfo::exists(path)) {
        if (error) error->clear();
        return true;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("не удалось открыть файл отметок удалённых кейсов");
        return false;
    }
    const QByteArray raw = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        if (error) *error = QStringLiteral("не удалось прочитать файл отметок удалённых кейсов");
        return false;
    }

    QByteArray plain = raw;
    if (DataProtection::isEncryptedContainer(raw)) {
        if (!dataKey || dataKey->isEmpty()) {
            if (error) *error = QStringLiteral("файл отметок удалённых кейсов защищён: выполните вход для доступа");
            return false;
        }
        if (!DataProtection::decrypt(raw, *dataKey, tombstoneAad(path), &plain, error)) {
            if (error && error->isEmpty()) {
                *error = QStringLiteral("не удалось прочитать файл отметок удалённых кейсов");
            }
            return false;
        }
    } else if (dataKey && !dataKey->isEmpty()) {
        if (error) *error = QStringLiteral("файл отметок удалённых кейсов имеет неподдерживаемый формат");
        return false;
    } else {}

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(plain, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("файл отметок удалённых кейсов повреждён");
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("format")).toString() != QStringLiteral("IBDC")
        || obj.value(QStringLiteral("version")).toInt(-1) != 1) {
        if (error) *error = QStringLiteral("файл отметок удалённых кейсов имеет неподдерживаемую версию");
        return false;
    }
    const QJsonValue arrVal = obj.value(QStringLiteral("deleted"));
    if (!arrVal.isArray()) {
        if (error) *error = QStringLiteral("файл отметок удалённых кейсов повреждён");
        return false;
    }
    const QJsonArray arr = arrVal.toArray();
    for (const QJsonValue &v : arr) {
        if (!v.isString()) {
            if (error) *error = QStringLiteral("файл отметок удалённых кейсов повреждён");
            return false;
        }
        const QString normalized = normalizeKey(v.toString());
        if (BuiltInCaseState::isBuiltInCaseKey(normalized)) {
            keys->insert(normalized);
        }
    }
    if (error) error->clear();
    return true;
}

bool writeTombstones(const QString &path, const QSet<QString> &keys, const QByteArray *dataKey, QString *error){
    QJsonArray arr;
    QStringList sorted = keys.values();
    sorted.sort();
    for (const QString &k : sorted) {
        if (BuiltInCaseState::isBuiltInCaseKey(k)) {
            arr.append(normalizeKey(k));
        }
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("format"), QStringLiteral("IBDC"));
    obj.insert(QStringLiteral("version"), 1);
    obj.insert(QStringLiteral("deleted"), arr);
    const QByteArray plain = QJsonDocument(obj).toJson(QJsonDocument::Compact);

    QByteArray toWrite = plain;
    if (dataKey && !dataKey->isEmpty()) {
        toWrite = DataProtection::encrypt(plain, *dataKey, tombstoneAad(path), error);
        if (toWrite.isEmpty()) {
            if (error && error->isEmpty()) *error = QStringLiteral("не удалось защитить файл отметок удалённых кейсов");
            return false;
        }
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(path, &dirError)) {
        if (error) *error = dirError.isEmpty() ? QStringLiteral("не удалось сохранить файл отметок удалённых кейсов") : dirError;
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("не удалось сохранить файл отметок удалённых кейсов");
        return false;
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)) {
        out.cancelWriting();
        if (error) *error = permError.isEmpty() ? QStringLiteral("не удалось установить права доступа к файлу отметок удалённых кейсов") : permError;
        return false;
    }
    if (out.write(toWrite) != toWrite.size()) {
        out.cancelWriting();
        if (error) *error = QStringLiteral("не удалось сохранить файл отметок удалённых кейсов");
        return false;
    }
    if (!out.commit()) {
        if (error) *error = QStringLiteral("не удалось сохранить файл отметок удалённых кейсов");
        return false;
    }
    ensurePrivateFilePermissions(path, nullptr);
    if (error) error->clear();
    return true;
}

} // namespace

bool BuiltInCaseState::isBuiltInCaseKey(const QString &key){
    const QString normalized = normalizeKey(key);
    for (const QString &k : expectedKeys()) {
        if (k == normalized) return true;
    }
    return false;
}

QString BuiltInCaseState::tombstonesPathForCasesPath(const QString &casesPath){
    const QFileInfo info(casesPath);
    return QDir(info.absoluteDir().absolutePath()).filePath(QStringLiteral("deleted_cases.json"));
}

bool BuiltInCaseState::isDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    const QString normalized = normalizeKey(key);
    if (!isBuiltInCaseKey(normalized)) {
        if (error) error->clear();
        return false;
    }
    QSet<QString> keys;
    if (!readTombstones(tombstonesPathForCasesPath(casesPath), dataKey, &keys, error)) {
        return false;
    }
    if (error) error->clear();
    return keys.contains(normalized);
}

bool BuiltInCaseState::markDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    const QString normalized = normalizeKey(key);
    if (!isBuiltInCaseKey(normalized)) {
        if (error) error->clear();
        return true;
    }
    const QString path = tombstonesPathForCasesPath(casesPath);
    QSet<QString> keys;
    if (!readTombstones(path, dataKey, &keys, error)) {
        return false;
    }
    if (keys.contains(normalized)) {
        if (error) error->clear();
        return true;
    }
    keys.insert(normalized);
    return writeTombstones(path, keys, dataKey, error);
}

bool BuiltInCaseState::unmarkDeleted(const QString &casesPath, const QString &key, const QByteArray *dataKey, QString *error){
    const QString normalized = normalizeKey(key);
    if (!isBuiltInCaseKey(normalized)) {
        if (error) error->clear();
        return true;
    }
    const QString path = tombstonesPathForCasesPath(casesPath);
    QSet<QString> keys;
    if (!readTombstones(path, dataKey, &keys, error)) {
        return false;
    }
    if (!keys.contains(normalized)) {
        if (error) error->clear();
        return true;
    }
    keys.remove(normalized);
    return writeTombstones(path, keys, dataKey, error);
}

} // namespace game