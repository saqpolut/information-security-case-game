#ifndef TOOLS_CASES_SOURCE_READER_H
#define TOOLS_CASES_SOURCE_READER_H

#include "core/models.h"

#include <QFile>
#include <QString>
#include <QStringList>
#include <QVector>

namespace game {
namespace tools {

inline bool loadSourceCases(const QString &sourcePath, QVector<CaseRecord> *cases, QString *error){
    QFile file(sourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("не удалось открыть файл исходных кейсов");
        }
        return false;
    }

    const QString text = QString::fromUtf8(file.readAll());
    const QStringList lines = text.split(QLatin1Char('\n'));

    enum class Section {
        None,
        Situation
    };

    cases->clear();
    Section section = Section::None;
    int caseIndex = -1;
    int stageIndex = -1;
    int optionIndex = -1;

    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }

        if (line.startsWith(QStringLiteral("CASE-"))) {
            CaseRecord record;
            record.stageCount = 3;
            cases->append(record);
            caseIndex = cases->size() - 1;
            stageIndex = -1;
            optionIndex = -1;
            section = Section::None;
            continue;
        }
        if (caseIndex < 0) {
            continue;
        }

        CaseRecord &record = (*cases)[caseIndex];

        if (line == QStringLiteral("Ситуация")) {
            section = Section::Situation;
            continue;
        }
        if (line.startsWith(QStringLiteral("Этап "))) {
            ++stageIndex;
            optionIndex = -1;
            section = Section::None;
            continue;
        }
        if (line.startsWith(QStringLiteral("Вариант "))) {
            ++optionIndex;
            section = Section::None;
            continue;
        }

        if (section == Section::Situation) {
            if (!record.situation.isEmpty()) {
                record.situation += QLatin1Char(' ');
            }
            record.situation += line;
            continue;
        }

        if (line.startsWith(QStringLiteral("Текст этапа:"))) {
            if (stageIndex >= 0 && stageIndex < 3) {
                record.stages[stageIndex].text =
                    line.mid(QStringLiteral("Текст этапа:").size()).trimmed();
            }
            continue;
        }
        if (line.startsWith(QStringLiteral("Дополнительный текст этапа:"))) {
            if (stageIndex >= 0 && stageIndex < 3) {
                const QString extra =
                    line.mid(QStringLiteral("Дополнительный текст этапа:").size()).trimmed();
                if (!record.stages[stageIndex].text.isEmpty() && !extra.isEmpty()) {
                    record.stages[stageIndex].text += QLatin1Char(' ');
                }
                record.stages[stageIndex].text += extra;
            }
            continue;
        }

        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const QString name = line.left(colon).trimmed();
            QString value = line.mid(colon + 1).trimmed();

            if (name == QStringLiteral("Ключ")) {
                value.remove(QLatin1Char('`'));
                record.key = value;
            } else if (name == QStringLiteral("Название")) {
                record.title = value;
            } else if (name == QStringLiteral("Тема")) {
                record.theme = value;
            } else if (name == QStringLiteral("Сложность")) {
                record.difficulty = static_cast<quint8>(value.toUInt());
            } else if (name == QStringLiteral("Текст ответа")) {
                if (stageIndex >= 0 && stageIndex < 3 && optionIndex >= 0 && optionIndex < 3) {
                    record.stages[stageIndex].options[optionIndex].text = value;
                }
            } else if (name == QStringLiteral("Баллы")) {
                value.replace(QChar(0x2212), QLatin1Char('-'));
                if (stageIndex >= 0 && stageIndex < 3 && optionIndex >= 0 && optionIndex < 3) {
                    record.stages[stageIndex].options[optionIndex].points =
                        static_cast<qint16>(value.toShort());
                }
            } else if (name == QStringLiteral("Последствие")) {
                if (stageIndex >= 0 && stageIndex < 3 && optionIndex >= 0 && optionIndex < 3) {
                    record.stages[stageIndex].options[optionIndex].consequence = value;
                }
            } else if (name == QStringLiteral("Объяснение")) {
                if (stageIndex >= 0 && stageIndex < 3 && optionIndex >= 0 && optionIndex < 3) {
                    record.stages[stageIndex].options[optionIndex].explanation = value;
                }
            }
            continue;
        }
    }

    if (cases->size() < 5) {
        if (error) {
            *error = QStringLiteral("ожидалось не меньше пяти исходных кейсов");
        }
        return false;
    }
    if (cases->size() > 5) {
        cases->resize(5);
    }

    for (const CaseRecord &record : *cases) {
        if (record.key.isEmpty() || record.title.isEmpty() || record.theme.isEmpty()
            || record.situation.isEmpty() || record.stageCount != 3) {
            if (error) {
                *error = QStringLiteral("исходный кейс заполнен не полностью");
            }
            return false;
        }
        for (int stage = 0; stage < 3; ++stage) {
            if (record.stages[stage].text.isEmpty()) {
                if (error) {
                    *error = QStringLiteral("этап исходного кейса заполнен не полностью");
                }
                return false;
            }
            for (int option = 0; option < 3; ++option) {
                if (record.stages[stage].options[option].text.isEmpty()) {
                    if (error) {
                        *error = QStringLiteral("вариант исходного кейса заполнен не полностью");
                    }
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace tools
} // namespace game

#endif // TOOLS_CASES_SOURCE_READER_H