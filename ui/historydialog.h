#ifndef UI_HISTORYDIALOG_H
#define UI_HISTORYDIALOG_H

#include <QByteArray>
#include <QDialog>
#include <QString>

class QLabel;
class QTableWidget;
class QTextBrowser;

class HistoryDialog : public QDialog{
    Q_OBJECT

public:
    explicit HistoryDialog(QString historyPath, QWidget *parent = nullptr, const QByteArray *dataKey = nullptr);

private slots:
    void showDetailsForRow(int row);

private:
    void loadHistory();
    void showEmptyState(const QString &message);

    QString m_historyPath;
    const QByteArray *m_dataKey = nullptr;
    QTableWidget *m_table = nullptr;
    QTextBrowser *m_details = nullptr;
    QLabel *m_statusLabel = nullptr;
};

#endif // UI_HISTORYDIALOG_H
