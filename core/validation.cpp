#include "validation.h"

#include <QChar>

namespace game {

namespace {

bool isControlCharacter(QChar character)
{
    const ushort value = character.unicode();
    return value < 0x20u || value == 0x7fu || (value >= 0x80u && value <= 0x9fu);
}

void addIssue(ValidationResult &result, const QString &field, const QString &message)
{
    result.issues.append(ValidationIssue{field, message});
}

void appendIssues(ValidationResult &target, const ValidationResult &source)
{
    for (const ValidationIssue &issue : source.issues) {
        target.issues.append(issue);
    }
}

QString fieldDisplayName(const QString &field)
{
    if (field == QLatin1String("key")) return QStringLiteral("Ключ");
    if (field == QLatin1String("title")) return QStringLiteral("Название");
    if (field == QLatin1String("theme")) return QStringLiteral("Тема");
    if (field == QLatin1String("situation")) return QStringLiteral("Ситуация");
    if (field.startsWith(QLatin1String("stages["))) {
        // stages[N].text or stages[N].options[M].text/consequence/explanation/points/maximum
        const int stageStart = 7;
        const int stageEnd = field.indexOf(QLatin1Char(']'));
        if (stageEnd > stageStart) {
            bool ok = false;
            const int stageIndex = field.mid(stageStart, stageEnd - stageStart).toInt(&ok);
            const int stageNum = ok ? (stageIndex + 1) : 0;
            const QString rest = field.mid(stageEnd + 1);
            if (rest == QLatin1String(".text")) {
                return stageNum > 0 ? QStringLiteral("Текст этапа %1").arg(stageNum)
                                    : QStringLiteral("Текст этапа");
            }
            if (rest.startsWith(QLatin1String(".options["))) {
                const int optStart = rest.indexOf(QLatin1Char('[')) + 1;
                const int optEnd = rest.indexOf(QLatin1Char(']'));
                if (optEnd > optStart) {
                    bool optOk = false;
                    const int optIndex = rest.mid(optStart, optEnd - optStart).toInt(&optOk);
                    const int optNum = optOk ? (optIndex + 1) : 0;
                    const QString tail = rest.mid(optEnd + 1);
                    const QString where = (stageNum > 0 && optNum > 0)
                            ? QStringLiteral(" (этап %1, вариант %2)").arg(stageNum).arg(optNum)
                            : QString();
                    if (tail == QLatin1String(".text")) return QStringLiteral("Текст варианта ответа%1").arg(where);
                    if (tail == QLatin1String(".consequence")) return QStringLiteral("Последствие%1").arg(where);
                    if (tail == QLatin1String(".explanation")) return QStringLiteral("Пояснение%1").arg(where);
                    if (tail == QLatin1String(".points")) return QStringLiteral("Баллы%1").arg(where);
                }
            }
            if (rest == QLatin1String(".maximum")) {
                return stageNum > 0 ? QStringLiteral("Максимальный балл этапа %1").arg(stageNum)
                                    : QStringLiteral("Максимальный балл этапа");
            }
        }
    }
    if (field.startsWith(QLatin1String("progress"))) return QStringLiteral("Прогресс");
    return field;
}

} // namespace

QString normalizeKey(const QString &raw)
{
    int first = 0;
    while (first < raw.size() && raw.at(first) == QLatin1Char(' ')) {
        ++first;
    }

    int last = raw.size() - 1;
    while (last >= first && raw.at(last) == QLatin1Char(' ')) {
        --last;
    }

    QString result;
    result.reserve(last - first + 1);
    for (int index = first; index <= last; ++index) {
        ushort value = raw.at(index).unicode();
        if (value >= 'a' && value <= 'z') {
            value = static_cast<ushort>(value - ('a' - 'A'));
        }
        result.append(QChar(value));
    }
    return result;
}

bool isValidKeyFormat(const QString &normalized)
{
    if (normalized.size() != 8) {
        return false;
    }
    if (normalized.left(5) != QLatin1String("CASE-")) {
        return false;
    }
    for (int index = 5; index < 8; ++index) {
        const ushort value = normalized.at(index).unicode();
        if (value < '0' || value > '9') {
            return false;
        }
    }
    return true;
}

bool keysEqual(const QString &a, const QString &b)
{
    return normalizeKey(a) == normalizeKey(b);
}

ValidationResult validateKey(const QString &raw, const QString &field)
{
    ValidationResult result;
    const QString normalized = normalizeKey(raw);

    if (!isValidKeyFormat(normalized)) {
        addIssue(result, field, QStringLiteral("ключ должен иметь формат CASE-NNN"));
        return result;
    }
    if (normalized.toUtf8().size() > FieldLimits::keyBytes - 1) {
        addIssue(result, field, QStringLiteral("Ключ превышает допустимую длину."));
    }
    return result;
}

ValidationResult validateText(const QString &value, int maxBytes, const QString &field)
{
    ValidationResult result;
    const QString name = fieldDisplayName(field);

    for (int index = 0; index < value.size(); ++index) {
        if (isControlCharacter(value.at(index))) {
            addIssue(result, field,
                     QStringLiteral("%1: текст содержит перевод строки или недопустимый управляющий символ.")
                         .arg(name));
            return result;
        }
    }

    if (value.toUtf8().size() > maxBytes) {
        addIssue(result, field,
                 QStringLiteral("%1: текст превышает допустимую длину.").arg(name));
    }
    return result;
}

ValidationResult validateProgress(const Progress &progress)
{
    ValidationResult result;

    if (progress.bestPercent > 100) {
        addIssue(result, QStringLiteral("progress.bestPercent"), QStringLiteral("процент должен быть в диапазоне 0..100"));
    }

    if (progress.attempts == 0) {
        if (progress.completed != 0) {
            addIssue(result, QStringLiteral("progress.completed"), QStringLiteral("при отсутствии прохождений кейс не должен быть завершён"));
        }
        if (progress.lastScore != 0) {
            addIssue(result, QStringLiteral("progress.lastScore"), QStringLiteral("при отсутствии прохождений балл должен быть равен нулю"));
        }
        if (progress.bestPercent != 0) {
            addIssue(result, QStringLiteral("progress.bestPercent"), QStringLiteral("при отсутствии прохождений процент должен быть равен нулю"));
        }
        for (int index = 0; index < 3; ++index) {
            if (progress.chosenOptions[static_cast<quint8>(index)] != 0) {
                addIssue(result, QStringLiteral("progress.chosenOptions"), QStringLiteral("при отсутствии прохождений варианты должны быть в начальном состоянии"));
                break;
            }
        }
        return result;
    }

    if (progress.completed != 1) {
        addIssue(result, QStringLiteral("progress.completed"), QStringLiteral("после сохранённого прохождения кейс должен быть завершён"));
    }
    for (int index = 0; index < 3; ++index) {
        if (progress.chosenOptions[static_cast<quint8>(index)] > 2) {
            addIssue(result, QStringLiteral("progress.chosenOptions"), QStringLiteral("номер выбранного варианта должен быть 0, 1 или 2"));
            break;
        }
    }
    return result;
}

ValidationResult validateCase(const CaseRecord &record)
{
    ValidationResult result;

    appendIssues(result, validateKey(record.key, QStringLiteral("key")));
    appendIssues(result, validateText(record.title, FieldLimits::titleBytes - 1, QStringLiteral("title")));
    appendIssues(result, validateText(record.theme, FieldLimits::themeBytes - 1, QStringLiteral("theme")));

    if (record.difficulty < FieldLimits::minDifficulty || record.difficulty > FieldLimits::maxDifficulty) {
        addIssue(result, QStringLiteral("difficulty"), QStringLiteral("сложность должна быть в диапазоне 1..3"));
    }

    appendIssues(result, validateText(record.situation, FieldLimits::situationBytes - 1, QStringLiteral("situation")));

    if (record.stageCount != FieldLimits::stageCount) {
        addIssue(result, QStringLiteral("stageCount"), QStringLiteral("кейс должен содержать три этапа"));
    }

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex) {
        const Stage &stage = record.stages[static_cast<quint8>(stageIndex)];
        const QString stagePrefix = QStringLiteral("stages[%1]").arg(stageIndex);

        appendIssues(result, validateText(stage.text, FieldLimits::stageTextBytes - 1,
                                           QStringLiteral("%1.text").arg(stagePrefix)));

        for (int optionIndex = 0; optionIndex < FieldLimits::optionsPerStage; ++optionIndex) {
            const Option &option = stage.options[static_cast<quint8>(optionIndex)];
            const QString optionPrefix = QStringLiteral("%1.options[%2]").arg(stagePrefix).arg(optionIndex);

            appendIssues(result, validateText(option.text, FieldLimits::optionTextBytes - 1,
                                               QStringLiteral("%1.text").arg(optionPrefix)));

            if (option.points < FieldLimits::minPoints || option.points > FieldLimits::maxPoints) {
                addIssue(result, QStringLiteral("%1.points").arg(optionPrefix),
                         QStringLiteral("балл должен быть в диапазоне -100..100"));
            }

            appendIssues(result, validateText(option.consequence, FieldLimits::consequenceBytes - 1,
                                               QStringLiteral("%1.consequence").arg(optionPrefix)));
            appendIssues(result, validateText(option.explanation, FieldLimits::explanationBytes - 1,
                                               QStringLiteral("%1.explanation").arg(optionPrefix)));
        }

        if (stageMaximum(stage) <= 0) {
            addIssue(result, QStringLiteral("%1.maximum").arg(stagePrefix),
                     QStringLiteral("максимальный балл этапа должен быть положительным"));
        }
    }

    appendIssues(result, validateProgress(record.progress));
    return result;
}

ValidationResult validateNoDuplicateKeys(const QVector<QString> &rawKeys)
{
    ValidationResult result;

    for (int first = 0; first < rawKeys.size(); ++first) {
        for (int second = first + 1; second < rawKeys.size(); ++second) {
            if (keysEqual(rawKeys.at(first), rawKeys.at(second))) {
                addIssue(result, QStringLiteral("keys"), QStringLiteral("дубликат ключа записи"));
                return result;
            }
        }
    }
    return result;
}

} // namespace game
