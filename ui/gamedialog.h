#ifndef UI_GAMEDIALOG_H
#define UI_GAMEDIALOG_H

#include "core/gameplay.h"
#include "core/models.h"
#include "storage/attempthistory.h"

#include <QDialog>
#include <QString>

#include <array>
#include <functional>

class QGroupBox;
class QLabel;
class QPushButton;
class QRadioButton;

class GameDialog : public QDialog{
    Q_OBJECT

public:
    using RandomPick = std::function<int(int bound)>;

    explicit GameDialog(const QString &casesPath, const game::CaseRecord &record, QWidget *parent = nullptr, const QByteArray *dataKey = nullptr);
    GameDialog(const QString &casesPath, const game::CaseRecord &record,
               RandomPick pickIndex, QWidget *parent = nullptr,
               QString historyPath = QString(), const QByteArray *dataKey = nullptr);

    bool saved() const;
    std::array<quint8, 3> displayOrderForStage(int stageIndex) const;

public slots:
    void reject() override;

private slots:
    void selectAnswer();
    void nextStep();
    void closeSaved();

private:
    void renderStage();
    void showFeedback(const game::GameAnswer &answer);
    void showSummaryAndSave();
    bool saveHistory(QString *error);
    QString buildSummaryText(bool historySaved, const QString &historyError = QString()) const;
    void setStatus(const QString &message, bool error = false);


    QString m_casesPath;
    const QByteArray *m_dataKey = nullptr;
    QString m_historyPath;
    game::CaseRecord m_record;
    game::GameSession m_session;
    std::array<std::array<quint8, 3>, 3> m_displayOrder{};
    bool m_saved = false;
    bool m_historySaved = false;
    bool m_resultReady = false;
    game::GameResult m_result;
    game::CaseAttemptRecord m_attemptRecord;
    QString m_progressWarning;
    QString m_historyWarning;

    QLabel *m_headerLabel = nullptr;
    QLabel *m_situationLabel = nullptr;
    QGroupBox *m_stageBox = nullptr;
    QLabel *m_stageLabel = nullptr;
    QLabel *m_stageText = nullptr;
    std::array<QRadioButton *, 3> m_options{};
    QPushButton *m_answerButton = nullptr;
    QGroupBox *m_feedbackBox = nullptr;
    QLabel *m_pointsLabel = nullptr;
    QLabel *m_consequenceLabel = nullptr;
    QLabel *m_explanationLabel = nullptr;
    QGroupBox *m_summaryBox = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_actionButton = nullptr;
    QPushButton *m_closeButton = nullptr;
};

#endif // UI_GAMEDIALOG_H