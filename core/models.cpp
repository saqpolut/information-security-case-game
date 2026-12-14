#include "models.h"

namespace game{

qint64 stageMaximum(const Stage &stage){
    qint64 result = stage.options.front().points;
    for (const Option &option : stage.options){
        if (option.points > result){
            result = option.points;
        }
    }
    return result;
}

qint64 caseMaximum(const CaseRecord &record){
    qint64 result = 0;
    for (const Stage &stage : record.stages){
        result += stageMaximum(stage);
    }
    return result;
}

qint64 rawScore(const CaseRecord &record){
    qint64 result = 0;
    for (int stageIndex = 0; stageIndex < 3; ++stageIndex){
        const quint8 optionIndex = record.progress.chosenOptions[static_cast<quint8>(stageIndex)];
        if (optionIndex < 3){
            result += record.stages[static_cast<quint8>(stageIndex)].options[optionIndex].points;
        }
    }
    return result;
}
}