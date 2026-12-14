#include "attempthistory.h"

#include "security/dataprotection.h"

#include "core/validation.h"
#include "storage/casestore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QUuid>

namespace game {

namespace {

constexpr const char *kFormat = "IBAH";
constexpr int kVersion = 1;

bool fail(QString *error, const QString &message){
    if (error) {
        *error = message;
    }
    return false;
}

bool isValidOptionIndex(int value){
    return value >= 0 && value <= 2;
}

bool readRequiredString(const QJsonObject &object, const QString &key, QString *value, QString *error){
    const QJsonValue jsonValue = object.value(key);
    if (!jsonValue.isString()) {
        return fail(error, QStringLiteral("поле %1 должно быть строкой").arg(key));
    }
    *value = jsonValue.toString();
    return true;
}

bool readRequiredInt(const QJsonObject &object, const QString &key, int *value, QString *error){
    const QJsonValue jsonValue = object.value(key);
    if (!jsonValue.isDouble()) {
        return fail(error, QStringLiteral("поле %1 должно быть числом").arg(key));
    }
    const double number = jsonValue.toDouble();
    const int integer = static_cast<int>(number);
    if (static_cast<double>(integer) != number) {
        return fail(error, QStringLiteral("поле %1 должно быть целым числом").arg(key));
    }
    *value = integer;
    return true;
}

bool readRequiredInt64(const QJsonObject &object, const QString &key, qint64 *value, QString *error){
    const QJsonValue jsonValue = object.value(key);
    if (!jsonValue.isDouble()) {
        return fail(error, QStringLiteral("поле %1 должно быть числом").arg(key));
    }
    const double number = jsonValue.toDouble();
    const qint64 integer = static_cast<qint64>(number);
    if (static_cast<double>(integer) != number) {
        return fail(error, QStringLiteral("поле %1 должно быть целым числом").arg(key));
    }
    *value = integer;
    return true;
}

bool readRequiredBool(const QJsonObject &object, const QString &key, bool *value, QString *error){
    const QJsonValue jsonValue = object.value(key);
    if (!jsonValue.isBool()) {
        return fail(error, QStringLiteral("поле %1 должно быть логическим").arg(key));
    }
    *value = jsonValue.toBool();
    return true;
}

bool validateSnapshotText(const QString &value, const QString &field, QString *error){
    const ValidationResult validation = validateText(value, 65535, field);
    if (validation.ok()) {
        return true;
    }
    return fail(error, validation.firstMessage());
}

QJsonObject optionToJson(const AttemptOptionSnapshot &option){
    QJsonObject object;
    object.insert(QStringLiteral("originalIndex"), static_cast<int>(option.originalIndex));
    object.insert(QStringLiteral("text"), option.text);
    object.insert(QStringLiteral("points"), static_cast<int>(option.points));
    object.insert(QStringLiteral("consequence"), option.consequence);
    object.insert(QStringLiteral("explanation"), option.explanation);
    return object;
}

QJsonObject stageToJson(const AttemptStageSnapshot &stage){
    QJsonObject object;
    object.insert(QStringLiteral("stageIndex"), static_cast<int>(stage.stageIndex));
    object.insert(QStringLiteral("stageText"), stage.stageText);
    object.insert(QStringLiteral("selectedOption"), optionToJson(stage.selectedOption));
    return object;
}

QJsonObject attemptToJson(const CaseAttemptRecord &attempt){
    QJsonObject object;
    object.insert(QStringLiteral("attemptId"), attempt.attemptId);
    object.insert(QStringLiteral("savedAt"), attempt.savedAtIso8601);
    object.insert(QStringLiteral("caseKey"), attempt.caseKey);
    object.insert(QStringLiteral("caseTitle"), attempt.caseTitle);
    object.insert(QStringLiteral("caseTheme"), attempt.caseTheme);
    object.insert(QStringLiteral("caseDifficulty"), static_cast<int>(attempt.caseDifficulty));
    object.insert(QStringLiteral("attemptNumber"), static_cast<int>(attempt.attemptNumber));
    object.insert(QStringLiteral("scoreRaw"), static_cast<int>(attempt.scoreRaw));
    object.insert(QStringLiteral("scoreMax"), static_cast<qint64>(attempt.scoreMax));
    object.insert(QStringLiteral("percent"), attempt.percent);
    object.insert(QStringLiteral("completed"), attempt.completed);

    QJsonArray chosen;
    for (quint8 index : attempt.chosenOptions) {
        chosen.append(static_cast<int>(index));
    }
    object.insert(QStringLiteral("chosenOptions"), chosen);

    QJsonArray stages;
    for (const AttemptStageSnapshot &stage : attempt.stages) {
        stages.append(stageToJson(stage));
    }
    object.insert(QStringLiteral("selectedStages"), stages);
    return object;
}

bool parseOption(const QJsonObject &object, AttemptOptionSnapshot *option, QString *error){
    int originalIndex = 0;
    int points = 0;
    if (!readRequiredInt(object, QStringLiteral("originalIndex"), &originalIndex, error)
        || !readRequiredString(object, QStringLiteral("text"), &option->text, error)
        || !readRequiredInt(object, QStringLiteral("points"), &points, error)
        || !readRequiredString(object, QStringLiteral("consequence"), &option->consequence, error)
        || !readRequiredString(object, QStringLiteral("explanation"), &option->explanation, error)) {
        return false;
    }
    if (!isValidOptionIndex(originalIndex)) {
        return fail(error, QStringLiteral("исходный индекс выбранного варианта должен быть 0, 1 или 2"));
    }
    if (points < -100 || points > 100) {
        return fail(error, QStringLiteral("баллы выбранного варианта вне диапазона"));
    }
    if (!validateSnapshotText(option->text, QStringLiteral("selectedOption.text"), error)
        || !validateSnapshotText(option->consequence, QStringLiteral("selectedOption.consequence"), error)
        || !validateSnapshotText(option->explanation, QStringLiteral("selectedOption.explanation"), error)) {
        return false;
    }
    option->originalIndex = static_cast<quint8>(originalIndex);
    option->points = static_cast<qint16>(points);
    return true;
}

bool parseStage(const QJsonObject &object, AttemptStageSnapshot *stage, QString *error){
    int stageIndex = 0;
    if (!readRequiredInt(object, QStringLiteral("stageIndex"), &stageIndex, error)
        || !readRequiredString(object, QStringLiteral("stageText"), &stage->stageText, error)) {
        return false;
    }
    if (stageIndex < 0 || stageIndex > 2) {
        return fail(error, QStringLiteral("номер этапа в истории должен быть 0, 1 или 2"));
    }
    if (!validateSnapshotText(stage->stageText, QStringLiteral("stageText"), error)) {
        return false;
    }
    const QJsonValue selected = object.value(QStringLiteral("selectedOption"));
    if (!selected.isObject()) {
        return fail(error, QStringLiteral("поле selectedOption должно быть объектом"));
    }
    if (!parseOption(selected.toObject(), &stage->selectedOption, error)) {
        return false;
    }
    stage->stageIndex = static_cast<quint8>(stageIndex);
    return true;
}

bool parseAttempt(const QJsonObject &object, CaseAttemptRecord *attempt, QString *error){
    int caseDifficulty = 0;
    int attemptNumber = 0;
    int scoreRaw = 0;
    qint64 scoreMax = 0;
    int percent = 0;
    bool completed = false;

    if (!readRequiredString(object, QStringLiteral("attemptId"), &attempt->attemptId, error)
        || !readRequiredString(object, QStringLiteral("savedAt"), &attempt->savedAtIso8601, error)
        || !readRequiredString(object, QStringLiteral("caseKey"), &attempt->caseKey, error)
        || !readRequiredString(object, QStringLiteral("caseTitle"), &attempt->caseTitle, error)
        || !readRequiredString(object, QStringLiteral("caseTheme"), &attempt->caseTheme, error)
        || !readRequiredInt(object, QStringLiteral("caseDifficulty"), &caseDifficulty, error)
        || !readRequiredInt(object, QStringLiteral("attemptNumber"), &attemptNumber, error)
        || !readRequiredInt(object, QStringLiteral("scoreRaw"), &scoreRaw, error)
        || !readRequiredInt64(object, QStringLiteral("scoreMax"), &scoreMax, error)
        || !readRequiredInt(object, QStringLiteral("percent"), &percent, error)
        || !readRequiredBool(object, QStringLiteral("completed"), &completed, error)) {
        return false;
    }

    if (attempt->attemptId.trimmed().isEmpty()) {
        return fail(error, QStringLiteral("идентификатор попытки пуст"));
    }
    const QDateTime savedAt = QDateTime::fromString(attempt->savedAtIso8601, Qt::ISODate);
    if (!savedAt.isValid()) {
        return fail(error, QStringLiteral("дата попытки имеет неверный формат"));
    }
    const QString normalizedKey = normalizeKey(attempt->caseKey);
    if (!isValidKeyFormat(normalizedKey)) {
        return fail(error, QStringLiteral("ключ кейса в истории имеет неверный формат"));
    }
    attempt->caseKey = normalizedKey;
    if (!validateSnapshotText(attempt->caseTitle, QStringLiteral("caseTitle"), error)
        || !validateSnapshotText(attempt->caseTheme, QStringLiteral("caseTheme"), error)) {
        return false;
    }
    if (caseDifficulty < 1 || caseDifficulty > 3) {
        return fail(error, QStringLiteral("сложность кейса в истории вне диапазона"));
    }
    if (attemptNumber < 1 || attemptNumber > std::numeric_limits<quint16>::max()) {
        return fail(error, QStringLiteral("номер попытки в истории вне диапазона"));
    }
    if (scoreMax <= 0) {
        return fail(error, QStringLiteral("максимум баллов в истории должен быть положительным"));
    }
    if (percent < 0 || percent > 100) {
        return fail(error, QStringLiteral("процент в истории вне диапазона"));
    }
    if (!completed) {
        return fail(error, QStringLiteral("в истории допускаются только завершённые попытки"));
    }

    const QJsonValue chosenValue = object.value(QStringLiteral("chosenOptions"));
    if (!chosenValue.isArray()) {
        return fail(error, QStringLiteral("поле chosenOptions должно быть массивом"));
    }
    const QJsonArray chosen = chosenValue.toArray();
    if (chosen.size() != 3) {
        return fail(error, QStringLiteral("поле chosenOptions должно содержать 3 элемента"));
    }
    for (int index = 0; index < 3; ++index) {
        const QJsonValue value = chosen.at(index);
        if (!value.isDouble()) {
            return fail(error, QStringLiteral("выбранный вариант должен быть числом"));
        }
        const double number = value.toDouble();
        const int integer = static_cast<int>(number);
        if (static_cast<double>(integer) != number || !isValidOptionIndex(integer)) {
            return fail(error, QStringLiteral("выбранный вариант должен быть 0, 1 или 2"));
        }
        attempt->chosenOptions[static_cast<std::size_t>(index)] = static_cast<quint8>(integer);
    }

    const QJsonValue stagesValue = object.value(QStringLiteral("selectedStages"));
    if (!stagesValue.isArray()) {
        return fail(error, QStringLiteral("поле selectedStages должно быть массивом"));
    }
    const QJsonArray stages = stagesValue.toArray();
    if (stages.size() != 3) {
        return fail(error, QStringLiteral("поле selectedStages должно содержать 3 этапа"));
    }

    std::array<bool, 3> seenStages{false, false, false};
    for (int index = 0; index < stages.size(); ++index) {
        if (!stages.at(index).isObject()) {
            return fail(error, QStringLiteral("этап истории должен быть объектом"));
        }
        AttemptStageSnapshot stage;
        if (!parseStage(stages.at(index).toObject(), &stage, error)) {
            return false;
        }
        if (seenStages[stage.stageIndex]) {
            return fail(error, QStringLiteral("этапы истории дублируются"));
        }
        if (stage.selectedOption.originalIndex != attempt->chosenOptions[stage.stageIndex]) {
            return fail(error, QStringLiteral("снимок варианта не соответствует исходному индексу"));
        }
        seenStages[stage.stageIndex] = true;
        attempt->stages[stage.stageIndex] = stage;
    }
    for (bool seen : seenStages) {
        if (!seen) {
            return fail(error, QStringLiteral("в истории должны быть все этапы"));
        }
    }

    attempt->caseDifficulty = static_cast<quint8>(caseDifficulty);
    attempt->attemptNumber = static_cast<quint16>(attemptNumber);
    attempt->scoreRaw = static_cast<qint32>(scoreRaw);
    attempt->scoreMax = scoreMax;
    attempt->percent = percent;
    attempt->completed = completed;
    return true;
}

QByteArray serializeAttempts(const QVector<CaseAttemptRecord> &attempts){
    QJsonArray array;
    for (const CaseAttemptRecord &attempt : attempts) {
        array.append(attemptToJson(attempt));
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QString::fromLatin1(kFormat));
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("attempts"), array);
    QJsonDocument document(root);
    return document.toJson(QJsonDocument::Indented);
}

bool parseDocument(const QByteArray &data, QVector<CaseAttemptRecord> *attempts, QString *error){
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(error, QStringLiteral("файл истории прохождений повреждён"));
    }

    const QJsonObject root = document.object();
    const QJsonValue formatValue = root.value(QStringLiteral("format"));
    const QJsonValue versionValue = root.value(QStringLiteral("version"));
    const QJsonValue attemptsValue = root.value(QStringLiteral("attempts"));
    if (!formatValue.isString() || formatValue.toString() != QString::fromLatin1(kFormat)) {
        return fail(error, QStringLiteral("неподдерживаемый формат файла истории прохождений"));
    }
    if (!versionValue.isDouble() || static_cast<int>(versionValue.toDouble()) != kVersion
        || static_cast<double>(static_cast<int>(versionValue.toDouble())) != versionValue.toDouble()) {
        return fail(error, QStringLiteral("неподдерживаемая версия файла истории прохождений"));
    }
    if (!attemptsValue.isArray()) {
        return fail(error, QStringLiteral("файл истории прохождений повреждён"));
    }

    QVector<CaseAttemptRecord> parsed;
    const QJsonArray array = attemptsValue.toArray();
    parsed.reserve(array.size());
    for (const QJsonValue &value : array) {
        if (!value.isObject()) {
            return fail(error, QStringLiteral("запись истории прохождений повреждена"));
        }
        CaseAttemptRecord attempt;
        if (!parseAttempt(value.toObject(), &attempt, error)) {
            return false;
        }
        parsed.append(attempt);
    }

    if (attempts) {
        *attempts = parsed;
    }
    return true;
}

} // namespace

AttemptHistoryStore::AttemptHistoryStore(QString filePath, const QByteArray *dataKey)
    : m_filePath(std::move(filePath))
    , m_dataKey(dataKey)
{}

QString AttemptHistoryStore::filePath() const{
    return m_filePath;
}

QString AttemptHistoryStore::defaultPathForCasesPath(const QString &casesPath){
    const QFileInfo info(casesPath.isEmpty() ? CaseStore::defaultPath() : casesPath);
    return QDir(info.absolutePath()).filePath(QStringLiteral("case_attempts.json"));
}

QString AttemptHistoryStore::makeAttemptId(){
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString AttemptHistoryStore::formatSavedAt(const QDateTime &dateTime){
    return dateTime.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'"));
}

CaseAttemptRecord AttemptHistoryStore::buildRecord(const CaseRecord &record, const GameResult &result,
                                                   const QString &attemptId, const QDateTime &savedAt){
    CaseAttemptRecord attempt;
    attempt.attemptId = attemptId;
    attempt.savedAtIso8601 = formatSavedAt(savedAt);
    attempt.caseKey = normalizeKey(record.key);
    attempt.caseTitle = record.title;
    attempt.caseTheme = record.theme;
    attempt.caseDifficulty = record.difficulty;
    attempt.attemptNumber = result.progress.attempts;
    attempt.scoreRaw = static_cast<qint32>(result.score);
    attempt.scoreMax = result.maximum;
    attempt.percent = result.percent;
    attempt.completed = result.progress.completed != 0;
    attempt.chosenOptions = result.progress.chosenOptions;

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        AttemptStageSnapshot stage;
        stage.stageIndex = static_cast<quint8>(stageIndex);
        stage.stageText = record.stages[static_cast<std::size_t>(stageIndex)].text;
        const quint8 originalIndex = attempt.chosenOptions[static_cast<std::size_t>(stageIndex)];
        const Option &option = record.stages[static_cast<std::size_t>(stageIndex)].options[originalIndex];
        stage.selectedOption.originalIndex = originalIndex;
        stage.selectedOption.text = option.text;
        stage.selectedOption.points = option.points;
        stage.selectedOption.consequence = option.consequence;
        stage.selectedOption.explanation = option.explanation;
        attempt.stages[static_cast<std::size_t>(stageIndex)] = stage;
    }
    return attempt;
}

static QByteArray historyAad(const QString &path){
    return QByteArray("IBHIST:") + QFileInfo(path).fileName().toUtf8();
}

static QString historyTooLargeError(qint64 actual, qint64 limit){
    return QStringLiteral("файл истории прохождений превышает допустимый размер (%1 байт, лимит %2 байт)").arg(actual).arg(limit);
}

static bool checkHistoryFileSize(const QFile &file, QString *error){
    const qint64 size = file.size();
    const qint64 limit = AttemptHistoryStore::kMaxHistoryEncryptedFileBytes;
    if (size > limit) {
        return fail(error, historyTooLargeError(size, limit));
    }
    return true;
}

bool AttemptHistoryStore::load(QVector<CaseAttemptRecord> *attempts, QString *error) const{
    if (!QFileInfo::exists(m_filePath)) {
        if (attempts) {
            attempts->clear();
        }
        if (error) {
            error->clear();
        }
        return true;
    }

    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(error, QStringLiteral("не удалось открыть файл истории прохождений"));
    }
    if (!checkHistoryFileSize(file, error)) {
        return false;
    }
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return fail(error, QStringLiteral("не удалось прочитать файл истории прохождений"));
    }
    if (data.trimmed().isEmpty()) {
        return fail(error, QStringLiteral("файл истории прохождений повреждён"));
    }
    if (DataProtection::isEncryptedContainer(data)) {
        if ((!m_dataKey || m_dataKey->isEmpty())) {
            return fail(error, QStringLiteral("файл истории прохождений зашифрован: выполните вход для доступа"));
        }
        QByteArray plain;
        if (!DataProtection::decrypt(data, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), historyAad(m_filePath), &plain, error)) {
            return false;
        }
        if (static_cast<qint64>(plain.size()) > kMaxHistoryPlainBytes) {
            return fail(error, historyTooLargeError(plain.size(), kMaxHistoryPlainBytes));
        }
        return parseDocument(plain, attempts, error);
    }
    if (static_cast<qint64>(data.size()) > kMaxHistoryPlainBytes) {
        return fail(error, historyTooLargeError(data.size(), kMaxHistoryPlainBytes));
    }
    return parseDocument(data, attempts, error);
}

bool AttemptHistoryStore::append(const CaseAttemptRecord &attempt, QString *error) const{
    bool existed = QFileInfo::exists(m_filePath);
    bool existingEncrypted = false;
    if (existed) {
        QFile f(m_filePath);
        if (!f.open(QIODevice::ReadOnly)) {
            return fail(error, QStringLiteral("не удалось открыть файл истории прохождений"));
        }
        if (!checkHistoryFileSize(f, error)) {
            return false;
        }
        const QByteArray raw = f.readAll();
        if (f.error() != QFileDevice::NoError) {
            return fail(error, QStringLiteral("не удалось прочитать файл истории прохождений"));
        }
        existingEncrypted = DataProtection::isEncryptedContainer(raw);
    }

    QVector<CaseAttemptRecord> attempts;
    if (!load(&attempts, error)) {
        return false;
    }

    for (const CaseAttemptRecord &existing : attempts) {
        if (existing.attemptId == attempt.attemptId) {
            if (error) {
                error->clear();
            }
            return true;
        }
    }

    attempts.append(attempt);
    const QByteArray payload = serializeAttempts(attempts);
    if (static_cast<qint64>(payload.size()) > kMaxHistoryPlainBytes) {
        return fail(error, historyTooLargeError(payload.size(), kMaxHistoryPlainBytes));
    }

    const bool hasKey = (m_dataKey && !m_dataKey->isEmpty());
    if (existed && !existingEncrypted) {
        if (!hasKey) {
            return fail(error, QStringLiteral("файл истории хранится в незашифрованном виде; для добавления записи и сохранения в защищённом формате выполните вход"));
        }
    } else {
        if (!hasKey) {
            return fail(error, QStringLiteral("для сохранения истории прохождений требуется ключ защиты данных"));
        }
    }

    QByteArray toWrite = DataProtection::encrypt(payload, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), historyAad(m_filePath), error);
    if (toWrite.isEmpty()) {
        return false;
    }
    if (static_cast<qint64>(toWrite.size()) > kMaxHistoryEncryptedFileBytes) {
        return fail(error, historyTooLargeError(toWrite.size(), kMaxHistoryEncryptedFileBytes));
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(m_filePath, &dirError)) {
        return fail(error, dirError);
    }
    QSaveFile out(m_filePath);
    if (!out.open(QIODevice::WriteOnly)) {
        return fail(error, QStringLiteral("не удалось открыть временный файл истории прохождений"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)) {
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    if (out.write(toWrite) != toWrite.size()) {
        out.cancelWriting();
        return fail(error, QStringLiteral("не удалось записать историю прохождений"));
    }
    if (!out.commit()) {
        return fail(error, QStringLiteral("не удалось зафиксировать файл истории прохождений"));
    }
    permError.clear();
    if (!ensurePrivateFilePermissions(m_filePath, &permError)) {
        if (error) {
            *error = QStringLiteral("Данные сохранены, но не удалось проверить/установить права доступа к файлу: %1").arg(permError);
        }
        return true;
    }
    if (error) {
        error->clear();
    }
    return true;
}
} // namespace game