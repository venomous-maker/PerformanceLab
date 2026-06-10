#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QFormLayout>
#include <QComboBox>
#include <QTabWidget>
#include <QProgressBar>
#include <QStatusBar>
#include <QStackedWidget>
#include <QButtonGroup>
#include <QTableWidget>
#include <QCheckBox>
#include <QRadioButton>
#include <QMap>
#include "uicomponents.h"
#include "testservice.h"
#include "systemmonitor.h"
#include "theme.h"

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    void navigateTo(PageId page);

private slots:
    void startTest();
    void stopTest();
    void sendSingle();
    void clearLogs();
    void exportLogs();
    void onMetricsUpdated(const TestMetrics &metrics);
    void onTestFinished();
    void onSingleResponse(const SingleResponse &response);
    void onSystemSnapshot(const SystemSnapshot &snapshot);
    void addLog(const QString &msg);
    void applyTheme();

private:
    // Services
    TestService *m_testService;
    SystemMonitor *m_sysMonitor;

    // Shell
    QStackedWidget *m_stack;
    QButtonGroup *m_navGroup;
    QLabel *m_pageTitle;
    QLabel *m_pageSubtitle;
    Palette m_palette;
    QString m_accent = PL_ACCENT_GREEN;
    bool m_isDarkMode = true;

    // Config inputs
    QLineEdit *endpointEdit;
    QComboBox *methodCombo;
    QSpinBox *threadCountSpin;
    QSpinBox *userCountSpin;
    QSpinBox *loadSpin;
    QSpinBox *durationSpin;
    UiComponents::KeyValueList *headersList;
    UiComponents::KeyValueList *paramsList;
    QTextEdit *payloadEdit;
    QComboBox *bodyTypeCombo;
    QComboBox *authTypeCombo;
    QLineEdit *authTokenEdit;
    QLineEdit *authUserEdit;
    QLineEdit *authPassEdit;
    QWidget *basicAuthWidget;
    QWidget *bearerAuthWidget;

    // Request (Postman-style) response panel
    QLabel *respStatusLabel;
    QLabel *respTimeLabel;
    QLabel *respSizeLabel;
    QTextEdit *respBodyEdit;
    QPushButton *sendButton;

    // Global actions
    QPushButton *startButton;
    QPushButton *stopButton;
    QProgressBar *testProgressBar;
    QLabel *statusLabel;

    // Dashboard
    UiComponents::CircularGauge *cpuGauge;
    UiComponents::CircularGauge *memGauge;
    UiComponents::CircularGauge *errGauge;
    UiComponents::InfoPanel *systemPanel;
    QLabel *hostValue, *osValue, *kernelValue, *cpuValue, *coresValue, *uptimeValue;
    UiComponents::StatCard *dashTotalCard;
    UiComponents::StatCard *dashSuccessCard;
    UiComponents::StatCard *dashFailedCard;
    UiComponents::StatCard *dashLatencyCard;

    // Metrics
    QMap<QString, UiComponents::MetricCard *> m_metricCards;
    UiComponents::RealTimeGraph *latencyGraph;
    UiComponents::RealTimeGraph *throughputGraph;

    // Results
    QTableWidget *resultsTable;
    TestConfig m_lastConfig;
    TestMetrics m_lastMetrics;

    // Settings
    QComboBox *themeCombo;
    QComboBox *accentCombo;
    QCheckBox *autoScrollCheck;

    // Logs
    QTextEdit *logArea;

    // Build helpers
    void setupUi();
    QWidget *buildSidebar();
    QWidget *buildHeaderBar();
    QWidget *createDashboardPage();
    QWidget *createLoadTestPage();
    QWidget *createRequestPage();
    QWidget *createMetricsPage();
    QWidget *createResultsPage();
    QWidget *createLogsPage();
    QWidget *createSettingsPage();

    TestConfig collectConfig() const;
    QString buildStyleSheet() const;
    void refreshSystemStaticInfo();
};

#endif // MAINWINDOW_H
