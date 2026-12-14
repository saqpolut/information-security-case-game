#include "gameplay.h"

#include "core/validation.h"

#include <QtGlobal>

#include <limits>
#include <utility>

namespace game{

namespace{

constexpr int gameplayStageCount = 3;

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

bool failResult(GameResult *result, const QString &message){
    if (result){
        *result = GameResult();
        result->message = message;
    }
    return false;
}

} // namespace

GameSession::GameSession(CaseRecord record) : m_record(std::move(record)){}

const CaseRecord &GameSession::record() const{
    return m_record;
}

int GameSession::stageCount() const{
    return gameplayStageCount;
}

int GameSession::currentStageIndex() const{
    return m_stageIndex;
}

bool GameSession::currentStageAnswered() const{
    return m_answered[static_cast<std::size_t>(m_stageIndex)];
}

bool GameSession::isFinished() const{
    for (int index = 0; index < gameplayStageCount; ++index){
        if (!m_answered[static_cast<std::size_t>(index)]){
            return false;
        }
    }
    return true;
}

std::array<quint8, 3> GameSession::chosenOptions() const{
    return m_chosenOptions;
}

qint64 GameSession::selectedScore() const{
    CaseRecord scored = m_record;
    for (int index = 0; index < gameplayStageCount; ++index) {
        scored.progress.chosenOptions[static_cast<quint8>(index)] =
                m_answered[static_cast<std::size_t>(index)] ? m_chosenOptions[static_cast<std::size_t>(index)] : static_cast<quint8>(255);
    }
    return rawScore(scored);
}

qint64 GameSession::maximumScore() const{
    return caseMaximum(m_record);
}

bool GameSession::selectOption(int optionIndex, GameAnswer *answer, QString *error){
    if (optionIndex < 0 || optionIndex >= 3){
        return fail(error, QStringLiteral("номер варианта должен быть 0, 1 или 2"));
    }
    if (isFinished() || currentStageAnswered()){
        return fail(error, QStringLiteral("на этом этапе вариант уже выбран"));
    }

    m_chosenOptions[static_cast<std::size_t>(m_stageIndex)] = static_cast<quint8>(optionIndex);
    m_answered[static_cast<std::size_t>(m_stageIndex)] = true;

    if (answer){
        const Option &option = m_record.stages[static_cast<quint8>(m_stageIndex)].options[static_cast<quint8>(optionIndex)];
        answer->points = option.points;
        answer->consequence = option.consequence;
        answer->explanation = option.explanation;
        answer->caseFinished = isFinished();
    }
    return true;
}

bool GameSession::advance(QString *error){
    if (!currentStageAnswered()){
        return fail(error, QStringLiteral("сначала выберите вариант ответа"));
    }
    if (isFinished()){
        return fail(error, QStringLiteral("кейс уже завершён"));
    }

    ++m_stageIndex;
    return true;
}

bool GameSession::buildResult(const Progress &previous, GameResult *result) const{
    if (!result){
        return false;
    }
    if (!isFinished()){
        return failResult(result, QStringLiteral("прохождение кейса не завершено"));
    }

    const qint64 maximum = caseMaximum(m_record);
    if (maximum <= 0){
        return failResult(result, QStringLiteral("максимум кейса должен быть положительным, результат не сохраняется"));
    }

    CaseRecord scored = m_record;
    scored.progress.chosenOptions = m_chosenOptions;
    const qint64 score = rawScore(scored);

    const qint64 effectiveScore = qMax<qint64>(0, score);
    qint64 percent = (200 * effectiveScore + maximum) / (2 * maximum);
    percent = qBound<qint64>(qint64(0), percent, qint64(100));

    if (previous.attempts == std::numeric_limits<quint16>::max()){
        return failResult(result, QStringLiteral("достигнут предел числа прохождений, результат не сохраняется"));
    }

    Progress progress;
    progress.attempts = static_cast<quint16>(previous.attempts + 1);
    progress.lastScore = static_cast<qint32>(score);
    progress.bestPercent = static_cast<quint8>( qMax<int>(previous.bestPercent, static_cast<int>(percent)));
    progress.completed = 1;
    progress.chosenOptions = m_chosenOptions;

    const ValidationResult validation = validateProgress(progress);
    if (!validation.ok()){
        return failResult(result, validation.firstMessage());
    }

    *result = GameResult();
    result->ok = true;
    result->progress = progress;
    result->score = score;
    result->maximum = maximum;
    result->percent = static_cast<int>(percent);
    return true;
}

} // namespace game