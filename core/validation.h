#ifndef CORE_VALIDATION_H
#define CORE_VALIDATION_H

#include "models.h"

#include <QString>
#include <QVector>

namespace game {

namespace FieldLimits{
    constexpr int keyBytes = 9;
    constexpr int titleBytes = 64;
    constexpr int themeBytes = 32;
    constexpr int situationBytes = 1408;
    constexpr int stageTextBytes = 448;
    constexpr int optionTextBytes = 384;
    constexpr int consequenceBytes = 320;
    constexpr int explanationBytes = 384;

    constexpr quint8 stageCount = 3;
    constexpr int optionsPerStage = 3;
    constexpr quint8 minDifficulty = 1;
    constexpr quint8 maxDifficulty = 3;
    constexpr qint16 minPoints = -100;
    constexpr qint16 maxPoints = 100;
} // namespace FieldLimits

struct ValidationIssue{
    QString field;
    QString message;
};

struct ValidationResult{
    QVector<ValidationIssue> issues;

    bool ok() const{
        return issues.isEmpty();
    }
    QString firstMessage() const{
        return issues.isEmpty() ? QString() : issues.first().message;
    }
};

QString normalizeKey(const QString &raw);
bool isValidKeyFormat(const QString &normalized);
bool keysEqual(const QString &a, const QString &b);

ValidationResult validateKey(const QString &raw, const QString &field = QStringLiteral("key"));
ValidationResult validateText(const QString &value, int maxBytes, const QString &field);
ValidationResult validateProgress(const Progress &progress);
ValidationResult validateCase(const CaseRecord &record);
ValidationResult validateNoDuplicateKeys(const QVector<QString> &rawKeys);

} // namespace game

#endif // CORE_VALIDATION_H