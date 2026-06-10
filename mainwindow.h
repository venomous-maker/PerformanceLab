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
#include <QListWidget>
#include <QTimer>
#include <QMap>
#include "uicomponents.h"
#include "testservice.h"
#include "systemmonitor.h"
#include "networkmanager.h"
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
    void exportResultsCsv();
    void addRouteRow(const QString &name = QString(), const QString &method = "GET",
                     const QString &url = QString(), int weight = 1);
    void importScenario();
    void exportScenario();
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
    NetworkManager *m_netManager;

    // Shell
    QStackedWidget *m_stack;
    QButtonGroup *m_navGroup;
    QLabel *m_pageTitle;
    QLabel *m_pageSubtitle;
    // Declared before m_palette: m_palette's initializer reads m_accent, and
    // members initialise in declaration order.
    QString m_accent = PL_ACCENT_GREEN;
    bool m_isDarkMode = true;
    Palette m_palette;

    // Config inputs
    QLineEdit *endpointEdit;
    QComboBox *methodCombo;
    QSpinBox *threadCountSpin;
    QSpinBox *userCountSpin;
    QSpinBox *loadSpin;
    QSpinBox *durationSpin;
    QComboBox *strategyCombo;
    QSpinBox *rampUpSpin;
    UiComponents::KeyValueList *headersList;
    UiComponents::KeyValueList *paramsList;
    QTextEdit *payloadEdit;
    QComboBox *bodyTypeCombo;
    QStackedWidget *bodyStack;
    UiComponents::KeyValueList *multipartFields;
    UiComponents::FileAttachmentList *fileAttachList;
    QLineEdit *binaryPathEdit;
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
    QTextEdit *respHeadersEdit;
    QTextEdit *reqHeadersEdit;
    QPushButton *sendButton;

    // Global actions
    QPushButton *startButton;
    QPushButton *stopButton;
    QProgressBar *testProgressBar;
    QLabel *statusLabel;

    // Dashboard
    UiComponents::CircularGauge *cpuGauge;
    UiComponents::CircularGauge *memGauge;
    UiComponents::CircularGauge *diskGauge;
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

    // Processes
    QTableWidget *procTable;
    QLineEdit *procSearch;
    QCheckBox *procAutoRefresh;
    QTimer *m_procTimer;

    // Routes (multi-endpoint scenario)
    QTableWidget *routesTable;
    QCheckBox *useRoutesCheck;

    // Network (virtual network / source-IP binding)
    QCheckBox *bindEnabledCheck;
    QComboBox *netModeCombo;
    QComboBox *rotationCombo;
    QListWidget *sourceIpList;
    QComboBox *ifaceCombo;
    QLineEdit *macvlanNameEdit;
    QLineEdit *aliasCidrEdit;
    QLabel *netHelperLabel;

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
    QWidget *createProcessesPage();
    void refreshProcesses();
    void signalSelectedProcess(int sig, const QString &actionLabel);
    QWidget *createLoadTestPage();
    QWidget *createRoutesPage();
    QWidget *createNetworkPage();
    QWidget *createRequestPage();
    void refreshSourceIps();
    QWidget *createMetricsPage();
    QWidget *createResultsPage();
    QWidget *createLogsPage();
    QWidget *createSettingsPage();

    [[nodiscard]]TestConfig collectConfig() const;
    [[nodiscard]]QString buildStyleSheet() const;
    void refreshSystemStaticInfo();
};

#endif // MAINWINDOW_H
