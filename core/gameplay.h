#ifndef CORE_GAMEPLAY_H
#define CORE_GAMEPLAY_H

#include "core/models.h"

#include <QString>

#include <array>

namespace game{

struct GameAnswer{
    qint16 points = 0;
    QString consequence;
    QString explanation;
    bool caseFinished = false;
};

struct GameResult{
    bool ok = false;
    QString message;
    Progress progress;
    qint64 score = 0;
    qint64 maximum = 0;
    int percent = 0;
};

class GameSession{
public:
    explicit GameSession(CaseRecord record);

    const CaseRecord &record() const;

    int stageCount() const;
    int currentStageIndex() const;
    bool currentStageAnswered() const;
    bool isFinished() const;

    std::array<quint8, 3> chosenOptions() const;
    qint64 selectedScore() const;
    qint64 maximumScore() const;

    bool selectOption(int optionIndex, GameAnswer *answer = nullptr, QString *error = nullptr);
    bool advance(QString *error = nullptr);

    bool buildResult(const Progress &previous, GameResult *result) const;

private:
    CaseRecord m_record;
    std::array<quint8, 3> m_chosenOptions{0, 0, 0};
    std::array<bool, 3> m_answered{false, false, false};
    int m_stageIndex = 0;
};

} // namespace game

#endif // CORE_GAMEPLAY_H
