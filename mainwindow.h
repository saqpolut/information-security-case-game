#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "security/sensitivebytes.h"
#include "ui/caseview.h"
#include "storage/query.h"

#include <QCloseEvent>
#include <QMainWindow>
#include <QStringList>

#include <array>

class QCompleter;
class QStringListModel;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QResizeEvent;
class QTableWidget;

class MainWindow : public QMainWindow{
    Q_OBJECT

public:
    explicit MainWindow(QString casesPath = QString(), QWidget *parent = nullptr,
                        game::SensitiveBytes dataKey = game::SensitiveBytes());
    ~MainWindow();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void showCases();
    void findByKey();
    void addCase();
    void editSelectedCase();
    void deleteSelectedCase();
    void playCase();
    void showTraining();
    void showHistory();
    void showAnalysis();
    void applyListQuery();

private:
    enum class ListSource {
        Primary,
        Selected
    };

    const game::CaseView &activeView() const;
    game::QuerySpec buildQuery() const;
    void refreshThemeSuggestions();
    void showCurrentList();
    void fillTable(const QVector<game::CaseRecord> &records);
    void updateTableColumnWidths();
    void showError(const QString &message);

    Ui::MainWindow *ui;
    game::SensitiveBytes m_dataKey;
    game::CaseView m_view;
    game::CaseView m_selectedView;
    ListSource m_listSource = ListSource::Primary;
    game::QuerySpec m_query;
    QTableWidget *m_table = nullptr;
    QLineEdit *m_keyEdit = nullptr;
    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_difficultyBox = nullptr;
    QComboBox *m_statusBox = nullptr;
    QComboBox *m_sortBox = nullptr;
    QComboBox *m_directionBox = nullptr;
    QLabel *m_statusLabel = nullptr;
    bool m_tableColumnsAdjustedByUser = false;
    bool m_adjustingTableColumns = false;
    std::array<int, 6> m_headerSectionWidths{};
};

#endif // MAINWINDOW_H
