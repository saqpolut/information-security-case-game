#ifndef UI_ANALYSISDIALOG_H
#define UI_ANALYSISDIALOG_H

#include "analysis/attemptreport.h"

#include <QByteArray>
#include <QDialog>

class QLabel;
class QPushButton;
class QTableWidget;

class AnalysisDialog : public QDialog{
    Q_OBJECT

public:
    explicit AnalysisDialog(QString historyPath, QWidget *parent = nullptr, const QByteArray *dataKey = nullptr);

    const game::AttemptReport &report() const;

private slots:
    void exportCsv();
    void exportTxt();

private:
    void loadAnalysis();
    void showEmptyState(const QString &message);
    void exportReport(game::AttemptReportFormat format);

    QString m_historyPath;
    const QByteArray *m_dataKey = nullptr;
    game::AttemptReport m_report;
    QLabel *m_statusLabel = nullptr;
    QTableWidget *m_casesTable = nullptr;
    QPushButton *m_csvButton = nullptr;
    QPushButton *m_txtButton = nullptr;
};

#endif
