#ifndef ANALYSIS_ATTEMPTREPORT_H
#define ANALYSIS_ATTEMPTREPORT_H

#include "storage/attempthistory.h"

#include <QByteArray>
#include <QString>
#include <QVector>

namespace game{

enum class AttemptReportFormat{
    Csv,
    Txt
};

struct AttemptReportCase{
    QString caseKey;
    QString caseTitle;
    QString caseTheme;
    quint8 difficulty = 0;
    int attemptsCount = 0;
    int completedCount = 0;
    qint32 bestScoreRaw = 0;
    qint64 bestScoreMax = 0;
    int bestPercent = 0;
    qint32 lastScoreRaw = 0;
    qint64 lastScoreMax = 0;
    int lastPercent = 0;
    QString firstSavedAt;
    QString lastSavedAt;
};

struct AttemptReportSummary{
    int attemptsCount = 0;
    int completedCount = 0;
};

struct AttemptReport{
    QVector<AttemptReportCase> cases;
    AttemptReportSummary summary;
};

AttemptReport buildAttemptReport(const QVector<CaseAttemptRecord> &attempts);
QByteArray renderAttemptReport(const AttemptReport &report, AttemptReportFormat format, QString *error = nullptr);
bool writeAttemptReport(const QString &path, const AttemptReport &report, AttemptReportFormat format, QString *error = nullptr);
QString attemptReportFilter(AttemptReportFormat format);
QString attemptReportDefaultFileName(AttemptReportFormat format);
}

#endif