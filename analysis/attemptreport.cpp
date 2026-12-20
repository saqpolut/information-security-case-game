#include "attemptreport.h"

#include <QDateTime>
#include <QMap>
#include <QSaveFile>
#include <QStringList>

namespace game{
namespace{

bool earlierAttempt(const CaseAttemptRecord &left, const CaseAttemptRecord &right){
    const QDateTime leftDate = QDateTime::fromString(left.savedAtIso8601, Qt::ISODate);
    const QDateTime rightDate = QDateTime::fromString(right.savedAtIso8601, Qt::ISODate);
    if (leftDate.isValid() && rightDate.isValid() && leftDate != rightDate){
        return leftDate < rightDate;
    }
    if (left.savedAtIso8601 != right.savedAtIso8601){
        return left.savedAtIso8601 < right.savedAtIso8601;
    }
    return left.attemptId < right.attemptId;
}

bool betterResult(const CaseAttemptRecord &left, const CaseAttemptRecord &right){
    if (left.percent != right.percent){
        return left.percent > right.percent;
    }
    if (left.scoreRaw != right.scoreRaw){
        return left.scoreRaw > right.scoreRaw;
    }
    return earlierAttempt(left, right);
}

QString csvField(const QString &value){
    QString escaped = value;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"") + escaped + QStringLiteral("\"");
}

void appendCsvRow(QStringList *rows, const QStringList &cells){
    QStringList quoted;
    quoted.reserve(cells.size());
    for (const QString &cell : cells){
        quoted.append(csvField(cell));
    }
    rows->append(quoted.join(QLatin1Char(',')));
}

QByteArray withUtf8Bom(const QString &text){
    QByteArray result("\xEF\xBB\xBF", 3);
    result.append(text.toUtf8());
    return result;
}

QString percentText(int percent){
    return QStringLiteral("%1%").arg(percent);
}

QString scoreText(qint32 scoreRaw, qint64 scoreMax){
    return QStringLiteral("%1 / %2").arg(scoreRaw).arg(scoreMax);
}
}

AttemptReport buildAttemptReport(const QVector<CaseAttemptRecord> &attempts){
    AttemptReport report;
    report.summary.attemptsCount = attempts.size();
    for (const CaseAttemptRecord &attempt : attempts){
        if (attempt.completed){
            ++report.summary.completedCount;
        }
    }

    QMap<QString, AttemptReportCase> byKey;
    QMap<QString, CaseAttemptRecord> firstAttempts;
    QMap<QString, CaseAttemptRecord> lastAttempts;
    QMap<QString, CaseAttemptRecord> bestAttempts;
    for (const CaseAttemptRecord &attempt : attempts){
        AttemptReportCase &item = byKey[attempt.caseKey];
        if (item.attemptsCount == 0){
            item.caseKey = attempt.caseKey;
            firstAttempts.insert(attempt.caseKey, attempt);
            lastAttempts.insert(attempt.caseKey, attempt);
            bestAttempts.insert(attempt.caseKey, attempt);
        }else{
            if (earlierAttempt(attempt, firstAttempts.value(attempt.caseKey))){
                firstAttempts.insert(attempt.caseKey, attempt);
            }
            if (earlierAttempt(lastAttempts.value(attempt.caseKey), attempt)){
                lastAttempts.insert(attempt.caseKey, attempt);
            }
            if (betterResult(attempt, bestAttempts.value(attempt.caseKey))){
                bestAttempts.insert(attempt.caseKey, attempt);
            }
        }
        item.caseTitle = attempt.caseTitle;
        item.caseTheme = attempt.caseTheme;
        item.difficulty = attempt.caseDifficulty;
        ++item.attemptsCount;
        if (attempt.completed){
            ++item.completedCount;
        }
    }

    for (const QString &key : byKey.keys()){
        AttemptReportCase &item = byKey[key];
        const CaseAttemptRecord &first = firstAttempts.value(key);
        const CaseAttemptRecord &last = lastAttempts.value(key);
        const CaseAttemptRecord &best = bestAttempts.value(key);
        item.firstSavedAt = first.savedAtIso8601;
        item.lastSavedAt = last.savedAtIso8601;
        item.bestScoreRaw = best.scoreRaw;
        item.bestScoreMax = best.scoreMax;
        item.bestPercent = best.percent;
        item.lastScoreRaw = last.scoreRaw;
        item.lastScoreMax = last.scoreMax;
        item.lastPercent = last.percent;
    }
    report.cases = byKey.values();
    return report;
}

QByteArray renderAttemptReport(const AttemptReport &report, AttemptReportFormat format, QString *error){
    if (format == AttemptReportFormat::Csv){
        QStringList rows;
        appendCsvRow(&rows, {QStringLiteral("Раздел"), QStringLiteral("Показатель"), QStringLiteral("Значение")});
        appendCsvRow(&rows, {QStringLiteral("Сводка"), QStringLiteral("Число прохождений"),
                             QString::number(report.summary.attemptsCount)});
        appendCsvRow(&rows, {QStringLiteral("Сводка"), QStringLiteral("Завершённые попытки"),
                             QString::number(report.summary.completedCount)});

        appendCsvRow(&rows, {QStringLiteral("По кейсам"),
                             QStringLiteral("Название"), QStringLiteral("Тема"),
                             QStringLiteral("Сложность"), QStringLiteral("Число прохождений"),
                             QStringLiteral("Лучший результат"),
                             QStringLiteral("Лучший процент"), QStringLiteral("Последний результат"),
                             QStringLiteral("Процент последней попытки"),
                             QStringLiteral("Первое сохранение"), QStringLiteral("Последнее сохранение")});
        for (const AttemptReportCase &item : report.cases){
            appendCsvRow(&rows, {QStringLiteral("По кейсам"), item.caseTitle, item.caseTheme,
                                 QString::number(item.difficulty), QString::number(item.attemptsCount),
                                 scoreText(item.bestScoreRaw, item.bestScoreMax),
                                 percentText(item.bestPercent), scoreText(item.lastScoreRaw, item.lastScoreMax),
                                 percentText(item.lastPercent), item.firstSavedAt, item.lastSavedAt});
        }

        if (error){
            error->clear();
        }
        return withUtf8Bom(rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n"));
    }

    if (format != AttemptReportFormat::Txt){
        if (error){
            *error = QStringLiteral("неподдерживаемый формат отчёта");
        }
        return {};
    }

    QStringList lines;
    lines.append(QStringLiteral("Анализ прохождений"));
    lines.append(QStringLiteral("Число прохождений: %1").arg(report.summary.attemptsCount));
    lines.append(QStringLiteral(""));
    lines.append(QStringLiteral("Статистика по кейсам"));
    if (report.cases.isEmpty()){
        lines.append(QStringLiteral("Нет данных."));
    }
    for (const AttemptReportCase &item : report.cases){
        lines.append(QStringLiteral("%1 | %2 | сложность %3 | прохождений %4 | лучший результат %5 (%6%) | последний результат %7 (%8%) | сохранено %9 - %10")
                     .arg(item.caseTitle, item.caseTheme)
                     .arg(item.difficulty)
                     .arg(item.attemptsCount)
                     .arg(scoreText(item.bestScoreRaw, item.bestScoreMax))
                     .arg(item.bestPercent)
                     .arg(scoreText(item.lastScoreRaw, item.lastScoreMax))
                     .arg(item.lastPercent)
                     .arg(item.firstSavedAt, item.lastSavedAt));
    }
    lines.append(QStringLiteral(""));
    if (error){
        error->clear();
    }
    return withUtf8Bom(lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}

bool writeAttemptReport(const QString &path, const AttemptReport &report,
                        AttemptReportFormat format, QString *error){
    const QByteArray data = renderAttemptReport(report, format, error);
    if (data.isEmpty()){
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)){
        if (error){
            *error = QStringLiteral("не удалось открыть файл отчёта для записи");
        }
        return false;
    }
    if (out.write(data) != data.size()){
        out.cancelWriting();
        if (error){
            *error = QStringLiteral("не удалось записать отчёт");
        }
        return false;
    }
    if (!out.commit()){
        if (error){
            *error = QStringLiteral("не удалось сохранить отчёт");
        }
        return false;
    }
    if (error){
        error->clear();
    }
    return true;
}

QString attemptReportFilter(AttemptReportFormat format){
    if (format == AttemptReportFormat::Csv){
        return QStringLiteral("CSV (*.csv)");
    }
    return QStringLiteral("Текст (*.txt)");
}

QString attemptReportDefaultFileName(AttemptReportFormat format){
    if (format == AttemptReportFormat::Csv){
        return QStringLiteral("analysis.csv");
    }
    return QStringLiteral("analysis.txt");
}
}