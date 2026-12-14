#ifndef STORAGE_ATTEMPTHISTORY_H
#define STORAGE_ATTEMPTHISTORY_H

#include "core/gameplay.h"
#include "core/models.h"

#include <QDateTime>
#include <QString>
#include <QVector>

#include <array>

namespace game {

struct AttemptOptionSnapshot {
    quint8 originalIndex = 0;
    QString text;
    qint16 points = 0;
    QString consequence;
    QString explanation;
};

struct AttemptStageSnapshot {
    quint8 stageIndex = 0;
    QString stageText;
    AttemptOptionSnapshot selectedOption;
};

struct CaseAttemptRecord {
    QString attemptId;
    QString savedAtIso8601;
    QString caseKey;
    QString caseTitle;
    QString caseTheme;
    quint8 caseDifficulty = 0;
    quint16 attemptNumber = 0;
    qint32 scoreRaw = 0;
    qint64 scoreMax = 0;
    int percent = 0;
    bool completed = true;
    std::array<quint8, 3> chosenOptions{0, 0, 0};
    std::array<AttemptStageSnapshot, 3> stages;
};

class AttemptHistoryStore{
public:
    static constexpr qint64 kMaxHistoryPlainBytes = 8 * 1024 * 1024;
    static constexpr qint64 kMaxHistoryEncryptedFileBytes = kMaxHistoryPlainBytes + 46;

    explicit AttemptHistoryStore(QString filePath, const QByteArray *dataKey = nullptr);
    AttemptHistoryStore(QString, QByteArray &&) = delete;

    QString filePath() const;

    bool load(QVector<CaseAttemptRecord> *attempts, QString *error = nullptr) const;
    bool append(const CaseAttemptRecord &attempt, QString *error = nullptr) const;

    static QString defaultPathForCasesPath(const QString &casesPath);
    static QString makeAttemptId();
    static QString formatSavedAt(const QDateTime &dateTime);
    static CaseAttemptRecord buildRecord(const CaseRecord &record, const GameResult &result, const QString &attemptId, const QDateTime &savedAt);

private:
    QString m_filePath;
    const QByteArray *m_dataKey = nullptr;
};

} // namespace game
#endif // STORAGE_ATTEMPTHISTORY_H