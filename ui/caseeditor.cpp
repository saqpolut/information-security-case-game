#include "caseeditor.h"

#include "core/validation.h"
#include "storage/attempthistory.h"
#include "storage/builtincasestate.h"
#include "storage/casestore.h"

#include <QFileInfo>
#include <QSet>

#include <utility>

namespace game {

namespace {

bool buildRecord(const QString &key,
                 const QString &title,
                 const QString &theme,
                 int difficulty,
                 const QString &situation,
                 const QStringList &stageTexts,
                 const QStringList &optionTexts,
                 const QVector<qint16> &points,
                 const QStringList &consequences,
                 const QStringList &explanations,
                 CaseRecord *record,
                 QString *error){
    if (stageTexts.size() != 3
        || optionTexts.size() != 9
        || points.size() != 9
        || consequences.size() != 9
        || explanations.size() != 9) {
        *error = QStringLiteral("Не удалось подготовить данные кейса.");
        return false;
    }

    record->key = key;
    record->title = title;
    record->theme = theme;
    record->difficulty = static_cast<quint8>(difficulty);
    record->situation = situation;
    record->stageCount = FieldLimits::stageCount;

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        Stage &stage = record->stages[static_cast<quint8>(stageIndex)];
        stage.text = stageTexts.at(stageIndex);
        for (int optionIndex = 0; optionIndex < 3; ++optionIndex) {
            const int index = stageIndex * 3 + optionIndex;
            Option &option = stage.options[static_cast<quint8>(optionIndex)];
            option.text = optionTexts.at(index);
            option.points = points.at(index);
            option.consequence = consequences.at(index);
            option.explanation = explanations.at(index);
        }
    }

    return true;
}

QString caseKeyForNumber(int number){
    return QStringLiteral("CASE-%1").arg(number, 3, 10, QLatin1Char('0'));
}

bool collectUsedCaseKeys(const QString &casesPath,
                         const QByteArray *dataKey,
                         QSet<QString> *usedKeys,
                         QString *error){
    CaseStore store(casesPath, dataKey);
    if (store.exists()) {
        const bool ok = store.forEachRecord([usedKeys](const CaseRecord &record, quint32) {
            usedKeys->insert(normalizeKey(record.key));
            return true;
        }, error);
        if (!ok) {
            if (error && error->isEmpty()) {
                *error = QStringLiteral("Не удалось проверить существующие кейсы. Попробуйте ещё раз.");
            }
            return false;
        }
    }

    const QString historyPath = AttemptHistoryStore::defaultPathForCasesPath(casesPath);
    if (!QFileInfo::exists(historyPath)) {
        return true;
    }

    AttemptHistoryStore historyStore(historyPath, dataKey);
    QVector<CaseAttemptRecord> attempts;
    QString historyError;
    if (!historyStore.load(&attempts, &historyError)) {
        if (error) {
            *error = QStringLiteral("Не удалось проверить сохранённые попытки. Новый кейс не сохранён. Попробуйте ещё раз.");
        }
        return false;
    }

    for (const CaseAttemptRecord &attempt : attempts) {
        const QString normalized = normalizeKey(attempt.caseKey);
        if (!normalized.isEmpty()) {
            usedKeys->insert(normalized);
        }
    }
    return true;
}

bool generateUniqueCaseKey(const QString &casesPath, const QByteArray *dataKey, QString *key, QString *error){
    QSet<QString> usedKeys;
    if (!collectUsedCaseKeys(casesPath, dataKey, &usedKeys, error)) {
        return false;
    }

    for (int number = 1; number <= 999; ++number) {
        const QString candidate = caseKeyForNumber(number);
        if (!usedKeys.contains(candidate)) {
            if (key) {
                *key = candidate;
            }
            if (error) {
                error->clear();
            }
            return true;
        }
    }

    if (error) {
        *error = QStringLiteral("Не удалось добавить кейс: достигнут предел количества кейсов.");
    }
    return false;
}

} // namespace

CaseEditor::CaseEditor(QString casesPath, const QByteArray *dataKey)
    : m_casesPath(casesPath.isEmpty() ? CaseStore::defaultPath() : std::move(casesPath))
    , m_dataKey(dataKey){
}

QString CaseEditor::casesPath() const{
    return m_casesPath;
}

CaseAddResult CaseEditor::addCase(const QString &title,
                                  const QString &theme,
                                  int difficulty,
                                  const QString &situation,
                                  const QStringList &stageTexts,
                                  const QStringList &optionTexts,
                                  const QVector<qint16> &points,
                                  const QStringList &consequences,
                                  const QStringList &explanations) const{
    CaseAddResult result;

    QString generatedKey;
    QString keyError;
    if (!generateUniqueCaseKey(m_casesPath, m_dataKey, &generatedKey, &keyError)) {
        result.message = keyError.isEmpty()
                             ? QStringLiteral("Не удалось добавить кейс. Попробуйте ещё раз.")
                             : keyError;
        return result;
    }

    CaseRecord record;
    QString preparationError;
    if (!buildRecord(generatedKey, title, theme, difficulty, situation, stageTexts, optionTexts,
                     points, consequences, explanations, &record, &preparationError)) {
        result.message = preparationError;
        return result;
    }

    const ValidationResult validation = validateCase(record);
    if (!validation.ok()) {
        result.message = validation.firstMessage();
        return result;
    }

    CaseStore store(m_casesPath, m_dataKey);
    QString error;
    if (!store.exists()) {
        if (!store.initializeEmpty(&error)) {
            result.message = QStringLiteral("Не удалось подготовить сохранение кейса. Попробуйте ещё раз.");
            return result;
        }
    }

    if (!store.add(record, &error)) {
        result.message = QStringLiteral("Не удалось сохранить кейс. Попробуйте ещё раз.");
        return result;
    }

    if (!error.isEmpty()) {
        result.message = error;
    }
    result.ok = true;
    return result;
}

CaseUpdateResult CaseEditor::updateCase(const QString &originalKey,
                                        const QString &title,
                                        const QString &theme,
                                        int difficulty,
                                        const QString &situation,
                                        const QStringList &stageTexts,
                                        const QStringList &optionTexts,
                                        const QVector<qint16> &points,
                                        const QStringList &consequences,
                                        const QStringList &explanations) const{
    CaseUpdateResult result;

    CaseRecord record;
    QString preparationError;
    if (!buildRecord(originalKey, title, theme, difficulty, situation, stageTexts, optionTexts,
                     points, consequences, explanations, &record, &preparationError)) {
        result.message = preparationError;
        return result;
    }

    CaseStore store(m_casesPath, m_dataKey);
    if (!store.exists()) {
        result.message = QStringLiteral("Пока нет кейсов для изменения.");
        return result;
    }

    QString error;
    CaseRecord existing;
    if (!store.findByKey(originalKey, &existing, &error)) {
        if (error == QStringLiteral("запись с таким ключом не найдена")) {
            result.message = QStringLiteral("Не удалось найти выбранный кейс. Попробуйте ещё раз.");
        } else {
            result.message = QStringLiteral("Не удалось сохранить изменения кейса. Попробуйте ещё раз.");
        }
        return result;
    }

    record.key = existing.key;
    record.progress = existing.progress;

    const ValidationResult validation = validateCase(record);
    if (!validation.ok()) {
        result.message = validation.firstMessage();
        return result;
    }

    if (!store.update(record, &error)) {
        result.message = QStringLiteral("Не удалось сохранить изменения кейса. Попробуйте ещё раз.");
        return result;
    }

    if (!error.isEmpty()) {
        result.message = error;
    }
    result.ok = true;
    return result;
}

CaseRemoveResult CaseEditor::removeCase(const QString &key) const{
    CaseRemoveResult result;

    CaseStore store(m_casesPath, m_dataKey);
    if (!store.exists()) {
        result.message = QStringLiteral("Пока нет кейсов для удаления.");
        return result;
    }

    QString error;
    const bool isBuiltIn = BuiltInCaseState::isBuiltInCaseKey(key);
    if (isBuiltIn) {
        if (!BuiltInCaseState::markDeleted(m_casesPath, key, m_dataKey, &error)) {
            result.message = QStringLiteral("Не удалось удалить кейс. Попробуйте ещё раз.");
            return result;
        }
    }

    if (!store.remove(key, &error)) {
        if (isBuiltIn) {
            game::CaseRecord stillThere;
            QString findErr;
            if (store.findByKey(key, &stillThere, &findErr)) {
                QString rbError;
                BuiltInCaseState::unmarkDeleted(m_casesPath, key, m_dataKey, &rbError);
            }
        }
        result.message = QStringLiteral("Не удалось удалить кейс. Попробуйте ещё раз.");
        return result;
    }

    if (!error.isEmpty()) {
        result.message = error;
    }
    result.ok = true;
    return result;
}

} // namespace game