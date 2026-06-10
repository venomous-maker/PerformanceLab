#include "mainwindow.h"
#include <QDateTime>
#include <QHeaderView>
#include <QGridLayout>
#include <QScrollArea>
#include <QFileDialog>
#include <QTextStream>
#include <QButtonGroup>
#include <QScrollBar>
#include <QAbstractItemView>

// ---------------------------------------------------------------------------
// Per-page header text, indexed by PageId.
// ---------------------------------------------------------------------------
struct PageMeta { QString title; QString subtitle; };
static const PageMeta kPageMeta[] = {
    {"Dashboard",  "Live system resources & test overview"},
    {"Load Test",  "Configure the load profile for your run"},
    {"Request",    "Build and preview a single request"},
    {"Metrics",    "Real-time performance metrics"},
    {"Results",    "History of completed test runs"},
    {"Logs",       "Activity & request log"},
    {"Settings",   "Appearance & application preferences"},
};

// Metric tiles shown on the Metrics page (data-driven via MetricSpec).
static const MetricSpec kMetricSpecs[] = {
    {"avg",    "Avg Latency", PL_ACCENT_BLUE},
    {"min",    "Min Latency", PL_ACCENT_GREEN},
    {"max",    "Max Latency", PL_ACCENT_ORANGE},
    {"p95",    "P95 Latency", PL_ACCENT_PURPLE},
    {"rps",    "Throughput",  PL_ACCENT_GREEN},
    {"total",  "Requests",    PL_ACCENT_BLUE},
    {"success","Success",     PL_ACCENT_GREEN},
    {"errors", "Errors",      PL_COLOR_ERROR},
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_testService(new TestService(this)),
      m_sysMonitor(new SystemMonitor(this)),
      m_palette(Palette::dark(m_accent)) {
    setupUi();
    setWindowTitle(QString("%1 %2 — System Testing Studio").arg(PL_APP_NAME, PL_APP_VERSION));
    resize(1100, 760);
    applyTheme();
    refreshSystemStaticInfo();

    connect(m_testService, &TestService::metricsUpdated, this, &MainWindow::onMetricsUpdated);
    connect(m_testService, &TestService::logMessage, this, &MainWindow::addLog);
    connect(m_testService, &TestService::progressUpdated, testProgressBar, &QProgressBar::setValue);
    connect(m_testService, &TestService::testFinished, this, &MainWindow::onTestFinished);
    connect(m_testService, &TestService::singleResponseReceived, this, &MainWindow::onSingleResponse);
    connect(m_sysMonitor, &SystemMonitor::snapshotReady, this, &MainWindow::onSystemSnapshot);

    m_sysMonitor->start(1500);
}

MainWindow::~MainWindow() {}

void MainWindow::setupUi() {
    QWidget *central = new QWidget(this);
    setCentralWidget(central);

    QHBoxLayout *rootLayout = new QHBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    rootLayout->addWidget(buildSidebar());

    // Content area: header bar + stacked pages.
    QWidget *content = new QWidget(this);
    QVBoxLayout *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    contentLayout->addWidget(buildHeaderBar());

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(createDashboardPage());
    m_stack->addWidget(createLoadTestPage());
    m_stack->addWidget(createRequestPage());
    m_stack->addWidget(createMetricsPage());
    m_stack->addWidget(createResultsPage());
    m_stack->addWidget(createLogsPage());
    m_stack->addWidget(createSettingsPage());
    contentLayout->addWidget(m_stack, 1);

    rootLayout->addWidget(content, 1);

    // Status bar.
    setStatusBar(new QStatusBar(this));
    statusLabel = new QLabel("● Ready", this);
    statusLabel->setObjectName("statusReady");
    statusBar()->addWidget(statusLabel);

    navigateTo(PageId::Dashboard);
}

// --- Sidebar -------------------------------------------------------------
QWidget *MainWindow::buildSidebar() {
    QWidget *sidebar = new QWidget(this);
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(PL_SIDEBAR_WIDTH);

    QVBoxLayout *layout = new QVBoxLayout(sidebar);
    layout->setContentsMargins(14, 18, 14, 18);
    layout->setSpacing(6);

    layout->addWidget(UiComponents::createLogoWidget(sidebar));
    layout->addSpacing(18);

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);

    const QVector<NavItem> items = defaultNavItems();
    for (const NavItem &item : items) {
        auto btn = new QPushButton(QString("  %1   %2").arg(item.icon, item.label), sidebar);
        btn->setObjectName("navButton");
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        const PageId page = item.page;
        m_navGroup->addButton(btn, static_cast<int>(page));
        connect(btn, &QPushButton::clicked, this, [this, page]() { navigateTo(page); });
        layout->addWidget(btn);
    }

    layout->addStretch();

    QLabel *footer = new QLabel(QString("v%1 · ⚡ PerformanceLab").arg(PL_APP_VERSION), sidebar);
    footer->setObjectName("sidebarFooter");
    layout->addWidget(footer);

    return sidebar;
}

// --- Header bar ----------------------------------------------------------
QWidget *MainWindow::buildHeaderBar() {
    QWidget *bar = new QWidget(this);
    bar->setObjectName("headerBar");
    bar->setFixedHeight(74);

    QHBoxLayout *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(24, 12, 24, 12);

    QVBoxLayout *titleLayout = new QVBoxLayout();
    titleLayout->setSpacing(2);
    m_pageTitle = new QLabel("Dashboard", bar);
    m_pageTitle->setObjectName("pageTitle");
    m_pageSubtitle = new QLabel("", bar);
    m_pageSubtitle->setObjectName("pageSubtitle");
    titleLayout->addWidget(m_pageTitle);
    titleLayout->addWidget(m_pageSubtitle);
    layout->addLayout(titleLayout);

    layout->addStretch();

    testProgressBar = new QProgressBar(bar);
    testProgressBar->setRange(0, 100);
    testProgressBar->setValue(0);
    testProgressBar->setFixedWidth(180);
    testProgressBar->setTextVisible(true);
    layout->addWidget(testProgressBar);

    startButton = new QPushButton("▶  Start", bar);
    startButton->setObjectName("startButton");
    startButton->setCursor(Qt::PointingHandCursor);
    stopButton = new QPushButton("■  Stop", bar);
    stopButton->setObjectName("stopButton");
    stopButton->setCursor(Qt::PointingHandCursor);
    stopButton->setEnabled(false);
    layout->addWidget(startButton);
    layout->addWidget(stopButton);

    connect(startButton, &QPushButton::clicked, this, &MainWindow::startTest);
    connect(stopButton, &QPushButton::clicked, this, &MainWindow::stopTest);

    return bar;
}

// --- Dashboard page ------------------------------------------------------
QWidget *MainWindow::createDashboardPage() {
    QScrollArea *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(18);

    // Gauges row.
    QFrame *gaugeCard = new QFrame(page);
    gaugeCard->setObjectName("card");
    QHBoxLayout *gaugeLayout = new QHBoxLayout(gaugeCard);
    gaugeLayout->setContentsMargins(20, 20, 20, 20);
    cpuGauge = new UiComponents::CircularGauge("CPU", PL_ACCENT_BLUE, page);
    cpuGauge->setCaption("usage");
    memGauge = new UiComponents::CircularGauge("Memory", PL_ACCENT_GREEN, page);
    memGauge->setCaption("used");
    errGauge = new UiComponents::CircularGauge("Error Rate", PL_COLOR_ERROR, page);
    errGauge->setCaption("of requests");
    gaugeLayout->addWidget(cpuGauge);
    gaugeLayout->addWidget(memGauge);
    gaugeLayout->addWidget(errGauge);
    layout->addWidget(gaugeCard);

    // Quick stats row.
    QHBoxLayout *statRow = new QHBoxLayout();
    statRow->setSpacing(14);
    dashTotalCard = new UiComponents::StatCard("\uf021", "Total Requests", "0", PL_ACCENT_BLUE, page);     // sync/arrows
    dashSuccessCard = new UiComponents::StatCard("\uf00c", "Successful", "0", PL_ACCENT_GREEN, page);      // check
    dashFailedCard  = new UiComponents::StatCard("\uf00d", "Failed", "0", PL_COLOR_ERROR, page);           // xmark
    dashLatencyCard = new UiComponents::StatCard("\uf2f2", "Avg Latency", "0 ms", PL_ACCENT_ORANGE, page); // stopwatch
    statRow->addWidget(dashTotalCard);
    statRow->addWidget(dashSuccessCard);
    statRow->addWidget(dashFailedCard);
    statRow->addWidget(dashLatencyCard);
    layout->addLayout(statRow);

    // System information panel.
    systemPanel = new UiComponents::InfoPanel("System Information", page);
    hostValue   = systemPanel->addRow("Hostname", "—");
    osValue     = systemPanel->addRow("Operating System", "—");
    kernelValue = systemPanel->addRow("Kernel", "—");
    cpuValue    = systemPanel->addRow("Processor", "—");
    coresValue  = systemPanel->addRow("Logical Cores", "—");
    uptimeValue = systemPanel->addRow("Uptime", "—");
    layout->addWidget(systemPanel);

    layout->addStretch();
    scroll->setWidget(page);
    return scroll;
}

// --- Load Test page ------------------------------------------------------
QWidget *MainWindow::createLoadTestPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *outer = new QVBoxLayout(page);
    outer->setContentsMargins(24, 24, 24, 24);

    QFrame *card = new QFrame(page);
    card->setObjectName("card");
    QFormLayout *form = new QFormLayout(card);
    form->setContentsMargins(24, 24, 24, 24);
    form->setVerticalSpacing(16);
    form->setHorizontalSpacing(24);

    endpointEdit = new QLineEdit("http://localhost:8080/api/test", page);
    methodCombo = new QComboBox(page);
    methodCombo->addItems({"GET", "POST", "PUT", "DELETE", "PATCH", "HEAD"});
    threadCountSpin = new QSpinBox(page);
    threadCountSpin->setRange(1, 1024);
    threadCountSpin->setValue(8);
    userCountSpin = new QSpinBox(page);
    userCountSpin->setRange(1, 10000);
    userCountSpin->setValue(50);
    loadSpin = new QSpinBox(page);
    loadSpin->setRange(1, 100000);
    loadSpin->setValue(500);
    loadSpin->setSuffix(" req/s");
    durationSpin = new QSpinBox(page);
    durationSpin->setRange(0, 36000);
    durationSpin->setValue(60);
    durationSpin->setSuffix(" s (0=∞)");

    form->addRow("Endpoint URL", endpointEdit);
    form->addRow("HTTP Method", methodCombo);
    form->addRow("Worker Threads", threadCountSpin);
    form->addRow("Concurrent Users", userCountSpin);
    form->addRow("Target Load Rate", loadSpin);
    form->addRow("Test Duration", durationSpin);

    outer->addWidget(card);
    outer->addStretch();
    return page;
}

// --- Request page (Postman-style) ---------------------------------------
QWidget *MainWindow::createRequestPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);

    // URL bar: method + url + send.
    QFrame *urlBar = new QFrame(page);
    urlBar->setObjectName("card");
    QHBoxLayout *urlLayout = new QHBoxLayout(urlBar);
    urlLayout->setContentsMargins(12, 12, 12, 12);

    QComboBox *reqMethod = new QComboBox(page);
    reqMethod->addItems({"GET", "POST", "PUT", "DELETE", "PATCH", "HEAD"});
    reqMethod->setObjectName("methodBadge");
    reqMethod->setFixedWidth(110);
    // Keep the request method mirrored into the shared methodCombo for runs.
    connect(reqMethod, &QComboBox::currentTextChanged, this, [this](const QString &m) {
        if (methodCombo) methodCombo->setCurrentText(m);
    });

    QLineEdit *reqUrl = new QLineEdit(page);
    reqUrl->setPlaceholderText("https://api.example.com/endpoint");
    // Mirror into endpointEdit so a run uses the same URL.
    connect(reqUrl, &QLineEdit::textChanged, this, [this](const QString &t) {
        if (endpointEdit) endpointEdit->setText(t);
    });

    sendButton = new QPushButton("Send  →", page);
    sendButton->setObjectName("sendButton");
    sendButton->setCursor(Qt::PointingHandCursor);

    urlLayout->addWidget(reqMethod);
    urlLayout->addWidget(reqUrl, 1);
    urlLayout->addWidget(sendButton);
    layout->addWidget(urlBar);

    // Sync initial values once the load-test widgets exist.
    if (endpointEdit) reqUrl->setText(endpointEdit->text());

    connect(sendButton, &QPushButton::clicked, this, &MainWindow::sendSingle);

    // Request detail tabs: Params / Headers / Body / Authorization.
    QTabWidget *tabs = new QTabWidget(page);

    paramsList = new UiComponents::KeyValueList("Query Parameters", page);
    tabs->addTab(paramsList, "Params");

    headersList = new UiComponents::KeyValueList("Headers", page);
    headersList->addField("Content-Type", "application/json");
    tabs->addTab(headersList, "Headers");

    // Body tab.
    QWidget *bodyTab = new QWidget(page);
    QVBoxLayout *bodyLayout = new QVBoxLayout(bodyTab);
    bodyTypeCombo = new QComboBox(bodyTab);
    bodyTypeCombo->addItems({"None", "JSON", "Raw Text", "Form URL-Encoded"});
    bodyTypeCombo->setCurrentText("JSON");
    bodyTypeCombo->setFixedWidth(200);
    payloadEdit = new QTextEdit(bodyTab);
    payloadEdit->setPlaceholderText("{\n  \"key\": \"value\"\n}");
    payloadEdit->setObjectName("codeEditor");
    bodyLayout->addWidget(bodyTypeCombo, 0, Qt::AlignLeft);
    bodyLayout->addWidget(payloadEdit, 1);
    tabs->addTab(bodyTab, "Body");

    // Authorization tab.
    QWidget *authTab = new QWidget(page);
    QVBoxLayout *authLayout = new QVBoxLayout(authTab);
    authTypeCombo = new QComboBox(authTab);
    authTypeCombo->addItems({"None", "Basic Auth", "Bearer Token"});
    authLayout->addWidget(new QLabel("Authorization Type", authTab));
    authLayout->addWidget(authTypeCombo);

    basicAuthWidget = new QWidget(authTab);
    QFormLayout *basicForm = new QFormLayout(basicAuthWidget);
    authUserEdit = new QLineEdit(basicAuthWidget);
    authPassEdit = new QLineEdit(basicAuthWidget);
    authPassEdit->setEchoMode(QLineEdit::Password);
    basicForm->addRow("Username", authUserEdit);
    basicForm->addRow("Password", authPassEdit);
    authLayout->addWidget(basicAuthWidget);

    bearerAuthWidget = new QWidget(authTab);
    QFormLayout *bearerForm = new QFormLayout(bearerAuthWidget);
    authTokenEdit = new QLineEdit(bearerAuthWidget);
    bearerForm->addRow("Token", authTokenEdit);
    authLayout->addWidget(bearerAuthWidget);

    auto updateAuthUi = [this](int index) {
        basicAuthWidget->setVisible(index == 1);
        bearerAuthWidget->setVisible(index == 2);
    };
    connect(authTypeCombo, &QComboBox::currentIndexChanged, updateAuthUi);
    updateAuthUi(0);
    authLayout->addStretch();
    tabs->addTab(authTab, "Authorization");

    layout->addWidget(tabs, 1);

    // Response panel.
    QFrame *respCard = new QFrame(page);
    respCard->setObjectName("card");
    QVBoxLayout *respLayout = new QVBoxLayout(respCard);

    QHBoxLayout *respHeader = new QHBoxLayout();
    QLabel *respTitle = new QLabel("RESPONSE", respCard);
    respTitle->setObjectName("panelTitle");
    respStatusLabel = new QLabel("—", respCard);
    respStatusLabel->setObjectName("respBadge");
    respTimeLabel = new QLabel("", respCard);
    respTimeLabel->setObjectName("infoValue");
    respSizeLabel = new QLabel("", respCard);
    respSizeLabel->setObjectName("infoValue");
    respHeader->addWidget(respTitle);
    respHeader->addStretch();
    respHeader->addWidget(respStatusLabel);
    respHeader->addWidget(respTimeLabel);
    respHeader->addWidget(respSizeLabel);
    respLayout->addLayout(respHeader);

    respBodyEdit = new QTextEdit(respCard);
    respBodyEdit->setReadOnly(true);
    respBodyEdit->setObjectName("codeEditor");
    respBodyEdit->setMinimumHeight(150);
    respBodyEdit->setPlaceholderText("Response body will appear here after you press Send.");
    respLayout->addWidget(respBodyEdit);

    layout->addWidget(respCard, 1);
    return page;
}

// --- Metrics page --------------------------------------------------------
QWidget *MainWindow::createMetricsPage() {
    QScrollArea *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(16);

    QGridLayout *grid = new QGridLayout();
    grid->setSpacing(14);
    int col = 0, row = 0;
    for (const MetricSpec &spec : kMetricSpecs) {
        auto *card = new UiComponents::MetricCard(spec.title, "—", spec.color, page);
        m_metricCards.insert(spec.key, card);
        grid->addWidget(card, row, col);
        if (++col == 4) { col = 0; ++row; }
    }
    layout->addLayout(grid);

    latencyGraph = new UiComponents::RealTimeGraph("Average Latency", "ms", PL_ACCENT_BLUE, page);
    throughputGraph = new UiComponents::RealTimeGraph("Throughput", "req/s", PL_ACCENT_GREEN, page);
    layout->addWidget(latencyGraph, 1);
    layout->addWidget(throughputGraph, 1);

    scroll->setWidget(page);
    return scroll;
}

// --- Results page --------------------------------------------------------
QWidget *MainWindow::createResultsPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);

    resultsTable = new QTableWidget(0, 9, page);
    const QStringList headers = {"Time", "Endpoint", "Method", "Total",
                                 "Success", "Failed", "Avg (ms)", "Error %", "req/s"};
    resultsTable->setHorizontalHeaderLabels(headers);
    resultsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    resultsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    resultsTable->verticalHeader()->setVisible(false);
    resultsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    resultsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    resultsTable->setAlternatingRowColors(true);

    QPushButton *clearResults = new QPushButton("Clear History", page);
    connect(clearResults, &QPushButton::clicked, this, [this]() { resultsTable->setRowCount(0); });

    layout->addWidget(resultsTable, 1);
    layout->addWidget(clearResults, 0, Qt::AlignLeft);
    return page;
}

// --- Logs page -----------------------------------------------------------
QWidget *MainWindow::createLogsPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);

    logArea = new QTextEdit(page);
    logArea->setReadOnly(true);
    logArea->setObjectName("logConsole");

    QHBoxLayout *actions = new QHBoxLayout();
    QPushButton *clearLogButton = new QPushButton("Clear Logs", page);
    QPushButton *exportLogButton = new QPushButton("Export…", page);
    connect(clearLogButton, &QPushButton::clicked, this, &MainWindow::clearLogs);
    connect(exportLogButton, &QPushButton::clicked, this, &MainWindow::exportLogs);
    actions->addWidget(clearLogButton);
    actions->addWidget(exportLogButton);
    actions->addStretch();

    layout->addWidget(logArea, 1);
    layout->addLayout(actions);
    return page;
}

// --- Settings page -------------------------------------------------------
QWidget *MainWindow::createSettingsPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *outer = new QVBoxLayout(page);
    outer->setContentsMargins(24, 24, 24, 24);

    QFrame *card = new QFrame(page);
    card->setObjectName("card");
    QFormLayout *form = new QFormLayout(card);
    form->setContentsMargins(24, 24, 24, 24);
    form->setVerticalSpacing(16);
    form->setHorizontalSpacing(24);

    themeCombo = new QComboBox(page);
    themeCombo->addItems({"Dark", "Light"});
    accentCombo = new QComboBox(page);
    accentCombo->addItems({"Green", "Blue", "Orange", "Purple"});
    autoScrollCheck = new QCheckBox("Auto-scroll log console", page);
    autoScrollCheck->setChecked(true);

    form->addRow("Theme", themeCombo);
    form->addRow("Accent Colour", accentCombo);
    form->addRow("Logs", autoScrollCheck);

    connect(themeCombo, &QComboBox::currentTextChanged, this, [this](const QString &t) {
        m_isDarkMode = (t == "Dark");
        applyTheme();
    });
    connect(accentCombo, &QComboBox::currentTextChanged, this, [this](const QString &c) {
        if (c == "Green")  m_accent = PL_ACCENT_GREEN;
        else if (c == "Blue")   m_accent = PL_ACCENT_BLUE;
        else if (c == "Orange") m_accent = PL_ACCENT_ORANGE;
        else if (c == "Purple") m_accent = PL_ACCENT_PURPLE;
        applyTheme();
    });

    outer->addWidget(card);
    outer->addStretch();
    return page;
}

// --- Navigation ----------------------------------------------------------
void MainWindow::navigateTo(PageId page) {
    const int idx = static_cast<int>(page);
    m_stack->setCurrentIndex(idx);
    m_pageTitle->setText(kPageMeta[idx].title);
    m_pageSubtitle->setText(kPageMeta[idx].subtitle);
    if (auto *btn = m_navGroup->button(idx))
        btn->setChecked(true);
}

// --- Theme ---------------------------------------------------------------
void MainWindow::applyTheme() {
    m_palette = m_isDarkMode ? Palette::dark(m_accent) : Palette::light(m_accent);
    setStyleSheet(buildStyleSheet());

    for (auto *gauge : {cpuGauge, memGauge, errGauge}) {
        if (!gauge) continue;
        gauge->setDark(m_isDarkMode);
    }
    if (cpuGauge) cpuGauge->setAccent(PL_ACCENT_BLUE);
    if (memGauge) memGauge->setAccent(m_accent);
    if (errGauge) errGauge->setAccent(PL_COLOR_ERROR);
    if (latencyGraph) latencyGraph->setDark(m_isDarkMode);
    if (throughputGraph) throughputGraph->setDark(m_isDarkMode);
}

QString MainWindow::buildStyleSheet() const {
    const Palette &p = m_palette;
    return QString(R"(
        QMainWindow, QWidget { background-color: %1; color: %5; font-size: 13px; }

        QWidget#sidebar { background-color: %3; border-right: 1px solid %4; }
        QLabel#logoText { font-size: 13px; color: %7; letter-spacing: 1px; }
        QLabel#sidebarFooter { color: %6; font-size: 11px; }
        QPushButton#navButton {
            text-align: left; padding: 11px 14px; border: none; border-radius: 8px;
            color: %6; font-size: 14px; background: transparent;
        }
        QPushButton#navButton:hover { background: %2; color: %5; }
        QPushButton#navButton:checked { background: %7; color: #ffffff; font-weight: 700; }

        QWidget#headerBar { background-color: %2; border-bottom: 1px solid %4; }
        QLabel#pageTitle { font-size: 22px; font-weight: 700; color: %5; }
        QLabel#pageSubtitle { font-size: 12px; color: %6; }

        QFrame#card {
            background-color: %2; border: 1px solid %4; border-radius: 12px;
        }
        QLabel#cardTitle { color: %6; font-size: 11px; font-weight: 700; letter-spacing: 1px; }
        QLabel#panelTitle { color: %7; font-size: 13px; font-weight: 700; letter-spacing: 1px; }
        QLabel#sectionLabel { color: %7; font-weight: 700; }
        QLabel#infoKey { color: %6; }
        QLabel#infoValue { color: %5; font-weight: 600; }

        QTabWidget::pane { border: 1px solid %4; border-radius: 8px; background: %2; }
        QTabBar::tab {
            background: transparent; padding: 9px 18px; color: %6;
            border: none; border-bottom: 2px solid transparent;
        }
        QTabBar::tab:selected { color: %7; border-bottom: 2px solid %7; font-weight: 700; }
        QTabBar::tab:hover { color: %5; }

        QLineEdit, QSpinBox, QComboBox, QTextEdit {
            background-color: %1; color: %5; border: 1px solid %4;
            padding: 8px; border-radius: 6px; selection-background-color: %7;
        }
        QLineEdit:focus, QSpinBox:focus, QComboBox:focus, QTextEdit:focus { border: 1px solid %7; }
        QComboBox::drop-down { border: none; width: 22px; }
        QTextEdit#codeEditor, QTextEdit#logConsole {
            background-color: %8; color: #d4d4d4;
            font-family: 'JetBrains Mono','Consolas','Monaco',monospace; font-size: 12px;
        }

        QComboBox#methodBadge { font-weight: 700; color: %7; }

        QPushButton {
            background-color: %2; border: 1px solid %4; border-radius: 6px;
            padding: 8px 14px; color: %5; font-weight: 600;
        }
        QPushButton:hover { border: 1px solid %7; }
        QPushButton#startButton, QPushButton#sendButton {
            background-color: %7; color: #ffffff; border: none; padding: 9px 18px; font-weight: 700;
        }
        QPushButton#startButton:hover, QPushButton#sendButton:hover { background-color: %7; }
        QPushButton#startButton:disabled { background-color: %4; color: %6; }
        QPushButton#stopButton { background-color: %9; color: #ffffff; border: none; padding: 9px 18px; font-weight: 700; }
        QPushButton#stopButton:disabled { background-color: %4; color: %6; }
        QPushButton#addFieldButton { background-color: %7; color: #ffffff; border: none; padding: 5px 12px; }
        QPushButton#removeFieldButton { color: %9; font-weight: 700; font-size: 16px; border: none; background: transparent; }

        QLabel#respBadge { color: #ffffff; background: %7; border-radius: 4px; padding: 2px 10px; font-weight: 700; }

        QProgressBar {
            border: 1px solid %4; border-radius: 6px; text-align: center;
            background: %1; color: %5; height: 22px;
        }
        QProgressBar::chunk { background-color: %7; border-radius: 5px; }

        QTableWidget {
            background-color: %2; border: 1px solid %4; border-radius: 8px;
            gridline-color: %4; alternate-background-color: %1;
        }
        QHeaderView::section {
            background-color: %3; color: %6; padding: 8px; border: none;
            border-bottom: 1px solid %4; font-weight: 700;
        }
        QTableWidget::item { padding: 6px; }
        QTableWidget::item:selected { background: %7; color: #ffffff; }

        QScrollArea { border: none; }
        QStatusBar { background-color: %3; color: %6; border-top: 1px solid %4; }
        QLabel#statusReady { color: %6; padding-left: 8px; }
        QCheckBox { color: %5; }
    )")
        .arg(p.background, p.surface, p.surfaceAlt, p.border, p.text,
             p.textMuted, p.accent, QStringLiteral("#15171c"), QStringLiteral(PL_COLOR_ERROR));
}

// --- Actions -------------------------------------------------------------
TestConfig MainWindow::collectConfig() const {
    TestConfig config;
    config.url = endpointEdit->text();
    config.method = methodCombo->currentText();
    config.threadCount = threadCountSpin->value();
    config.userCount = userCountSpin->value();
    config.loadRate = loadSpin->value();
    config.duration = durationSpin->value();
    config.headers = headersList->items();
    config.payload = (bodyTypeCombo->currentText() == "None") ? QString() : payloadEdit->toPlainText();
    config.authType = authTypeCombo->currentText();
    config.authUser = authUserEdit->text();
    config.authPass = authPassEdit->text();
    config.authToken = authTokenEdit->text();
    return config;
}

void MainWindow::startTest() {
    m_lastConfig = collectConfig();
    startButton->setEnabled(false);
    stopButton->setEnabled(true);
    statusLabel->setText("● Running…");
    statusLabel->setStyleSheet(QString("color: %1; padding-left: 8px;").arg(PL_ACCENT_GREEN));
    latencyGraph->clear();
    throughputGraph->clear();
    m_testService->start(m_lastConfig);
}

void MainWindow::stopTest() {
    m_testService->stop();
}

void MainWindow::sendSingle() {
    m_testService->sendSingleRequest(collectConfig());
    respStatusLabel->setText("…");
    respBodyEdit->setPlaceholderText("Waiting for response…");
}

void MainWindow::onSingleResponse(const SingleResponse &resp) {
    const QString status = resp.statusCode ? QString::number(resp.statusCode)
                                           : QStringLiteral("ERR");
    respStatusLabel->setText(status);
    QString badgeColor = PL_ACCENT_GREEN;
    if (resp.statusCode >= 400 || resp.statusCode == 0) badgeColor = PL_COLOR_ERROR;
    else if (resp.statusCode >= 300) badgeColor = PL_ACCENT_ORANGE;
    respStatusLabel->setStyleSheet(QString("color:#fff; background:%1; border-radius:4px; padding:2px 10px; font-weight:700;").arg(badgeColor));
    respTimeLabel->setText(QString("⏱ %1 ms").arg(resp.latencyMs));
    respSizeLabel->setText(QString("⤓ %1 B").arg(resp.sizeBytes));
    respBodyEdit->setPlainText(resp.error.isEmpty() ? resp.body : resp.error);
}

void MainWindow::onTestFinished() {
    startButton->setEnabled(true);
    stopButton->setEnabled(false);
    statusLabel->setText("● Ready");
    statusLabel->setStyleSheet(QString("color: %1; padding-left: 8px;").arg(m_palette.textMuted));

    // Append a row to the Results history table.
    const int row = resultsTable->rowCount();
    resultsTable->insertRow(row);
    const QStringList cells = {
        QDateTime::currentDateTime().toString("hh:mm:ss"),
        m_lastConfig.url,
        m_lastConfig.method,
        QString::number(m_lastMetrics.totalRequests),
        QString::number(m_lastMetrics.successRequests),
        QString::number(m_lastMetrics.failedRequests),
        QString::number(m_lastMetrics.avgLatency, 'f', 1),
        QString::number(m_lastMetrics.errorRate, 'f', 1),
        QString::number(m_lastMetrics.throughput, 'f', 1),
    };
    for (int c = 0; c < cells.size(); ++c)
        resultsTable->setItem(row, c, new QTableWidgetItem(cells.at(c)));
}

void MainWindow::onMetricsUpdated(const TestMetrics &m) {
    m_lastMetrics = m;

    m_metricCards["avg"]->setValue(QString::number(m.avgLatency, 'f', 1) + " ms");
    m_metricCards["min"]->setValue(QString::number(m.minLatency, 'f', 0) + " ms");
    m_metricCards["max"]->setValue(QString::number(m.maxLatency, 'f', 0) + " ms");
    m_metricCards["p95"]->setValue(QString::number(m.p95Latency, 'f', 0) + " ms");
    m_metricCards["rps"]->setValue(QString::number(m.throughput, 'f', 1));
    m_metricCards["total"]->setValue(QString::number(m.totalRequests));
    m_metricCards["success"]->setValue(QString::number(m.successRequests));
    m_metricCards["errors"]->setValue(QString::number(m.failedRequests));

    latencyGraph->addDataPoint(m.avgLatency);
    throughputGraph->addDataPoint(m.currentRps);

    errGauge->setValue(m.errorRate);

    dashTotalCard->setValue(QString::number(m.totalRequests));
    dashSuccessCard->setValue(QString::number(m.successRequests));
    dashFailedCard->setValue(QString::number(m.failedRequests));
    dashLatencyCard->setValue(QString::number(m.avgLatency, 'f', 0) + " ms");
}

void MainWindow::onSystemSnapshot(const SystemSnapshot &snap) {
    cpuGauge->setValue(snap.cpuPercent);
    memGauge->setValue(snap.memPercent);
    memGauge->setCaption(QString("%1 / %2 MB")
                             .arg(qRound(snap.memUsedMB))
                             .arg(qRound(snap.memTotalMB)));
    uptimeValue->setText(SystemMonitor::formatUptime(snap.uptimeSec));
}

void MainWindow::refreshSystemStaticInfo() {
    hostValue->setText(m_sysMonitor->hostName());
    osValue->setText(m_sysMonitor->osName());
    kernelValue->setText(m_sysMonitor->kernelVersion());
    cpuValue->setText(m_sysMonitor->cpuModel());
    coresValue->setText(QString::number(m_sysMonitor->cpuCores()));
}

void MainWindow::addLog(const QString &msg) {
    const QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    logArea->append(QString("[%1] %2").arg(timestamp, msg));
    if (autoScrollCheck && autoScrollCheck->isChecked())
        logArea->verticalScrollBar()->setValue(logArea->verticalScrollBar()->maximum());
}

void MainWindow::clearLogs() {
    logArea->clear();
}

void MainWindow::exportLogs() {
    const QString path = QFileDialog::getSaveFileName(this, "Export Logs",
                                                      "performancelab-log.txt", "Text Files (*.txt)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&file);
        out << logArea->toPlainText();
        addLog("Logs exported to " + path);
    }
}
