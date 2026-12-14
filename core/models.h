#ifndef CORE_MODELS_H
#define CORE_MODELS_H

#include <QtGlobal>

#include <array>
#include <QString>

namespace game{

struct Option{
    QString text;
    qint16 points = 0;
    QString consequence;
    QString explanation;
};

struct Stage{
    QString text;
    std::array<Option, 3> options;
};

struct Progress{
    quint16 attempts = 0;
    qint32 lastScore = 0;
    quint8 bestPercent = 0;
    quint8 completed = 0;
    std::array<quint8, 3> chosenOptions{0, 0, 0};
};

struct CaseRecord{
    QString key;
    QString title;
    QString theme;
    quint8 difficulty = 0;
    QString situation;
    quint8 stageCount = 0;
    std::array<Stage, 3> stages;
    Progress progress;
};

qint64 stageMaximum(const Stage &stage);
qint64 caseMaximum(const CaseRecord &record);
qint64 rawScore(const CaseRecord &record);

} // namespace game

#endif // CORE_MODELS_H