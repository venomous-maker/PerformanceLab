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
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMessageBox>
#include <csignal>

// ---------------------------------------------------------------------------
// Per-page header text, indexed by PageId.
// ---------------------------------------------------------------------------
struct PageMeta { QString title; QString subtitle; };
static const PageMeta kPageMeta[] = {
    {"Dashboard",  "Live system resources & test overview"},
    {"Processes",  "Running processes — search, stop & kill"},
    {"Load Test",  "Configure the load profile for your run"},
    {"Routes",     "Define multi-endpoint scenarios & weighted traffic"},
    {"Network",    "Virtual network & source-IP binding (owned IPs only)"},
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
    {"p50",    "P50 Latency", PL_ACCENT_BLUE},
    {"p95",    "P95 Latency", PL_ACCENT_PURPLE},
    {"p99",    "P99 Latency", PL_ACCENT_PURPLE},
    {"rps",    "Throughput",  PL_ACCENT_GREEN},
    {"total",  "Requests",    PL_ACCENT_BLUE},
    {"success","Success",     PL_ACCENT_GREEN},
    {"errors", "Errors",      PL_COLOR_ERROR},
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_testService(new TestService(this)),
      m_sysMonitor(new SystemMonitor(this)),
      m_netManager(new NetworkManager(this)),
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

    connect(m_netManager, &NetworkManager::log, this, &MainWindow::addLog);
    connect(m_netManager, &NetworkManager::sourcesChanged, this, &MainWindow::refreshSourceIps);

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
    m_stack->addWidget(createProcessesPage());
    m_stack->addWidget(createLoadTestPage());
    m_stack->addWidget(createRoutesPage());
    m_stack->addWidget(createNetworkPage());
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
    diskGauge = new UiComponents::CircularGauge("Disk", PL_ACCENT_PURPLE, page);
    diskGauge->setCaption("used");
    errGauge = new UiComponents::CircularGauge("Error Rate", PL_COLOR_ERROR, page);
    errGauge->setCaption("of requests");
    gaugeLayout->addWidget(cpuGauge);
    gaugeLayout->addWidget(memGauge);
    gaugeLayout->addWidget(diskGauge);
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

// --- Processes page ------------------------------------------------------
QWidget *MainWindow::createProcessesPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);

    // Toolbar: search + refresh + auto-refresh.
    QHBoxLayout *toolbar = new QHBoxLayout();
    procSearch = new QLineEdit(page);
    procSearch->setPlaceholderText("🔍  Filter by name or PID…");
    procSearch->setClearButtonEnabled(true);
    QPushButton *refreshBtn = new QPushButton("↻ Refresh", page);
    procAutoRefresh = new QCheckBox("Auto", page);
    procAutoRefresh->setChecked(true);
    procAutoRefresh->setToolTip("Refresh the list every 3 seconds");
    toolbar->addWidget(procSearch, 1);
    toolbar->addWidget(refreshBtn);
    toolbar->addWidget(procAutoRefresh);
    layout->addLayout(toolbar);

    // Process table.
    procTable = new QTableWidget(0, 5, page);
    procTable->setHorizontalHeaderLabels({"PID", "Name", "State", "Memory", "Threads"});
    QHeaderView *ph = procTable->horizontalHeader();
    ph->setSectionResizeMode(1, QHeaderView::Stretch);
    ph->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    procTable->verticalHeader()->setVisible(false);
    procTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    procTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    procTable->setSelectionMode(QAbstractItemView::SingleSelection);
    procTable->setAlternatingRowColors(true);
    procTable->setSortingEnabled(true);
    layout->addWidget(procTable, 1);

    // Action buttons.
    QHBoxLayout *actions = new QHBoxLayout();
    QPushButton *stopBtn   = new QPushButton("⏸ Stop (SIGSTOP)", page);
    QPushButton *contBtn   = new QPushButton("▶ Resume (SIGCONT)", page);
    QPushButton *termBtn   = new QPushButton("✖ Terminate (SIGTERM)", page);
    QPushButton *killBtn   = new QPushButton("☠ Force Kill (SIGKILL)", page);
    killBtn->setObjectName("stopButton");
    actions->addWidget(stopBtn);
    actions->addWidget(contBtn);
    actions->addWidget(termBtn);
    actions->addStretch();
    actions->addWidget(killBtn);
    layout->addLayout(actions);

    connect(refreshBtn, &QPushButton::clicked, this, &MainWindow::refreshProcesses);
    connect(procSearch, &QLineEdit::textChanged, this, &MainWindow::refreshProcesses);
    connect(stopBtn, &QPushButton::clicked, this, [this]() { signalSelectedProcess(SIGSTOP, "stop"); });
    connect(contBtn, &QPushButton::clicked, this, [this]() { signalSelectedProcess(SIGCONT, "resume"); });
    connect(termBtn, &QPushButton::clicked, this, [this]() { signalSelectedProcess(SIGTERM, "terminate"); });
    connect(killBtn, &QPushButton::clicked, this, [this]() { signalSelectedProcess(SIGKILL, "kill"); });

    m_procTimer = new QTimer(this);
    connect(m_procTimer, &QTimer::timeout, this, [this]() {
        if (procAutoRefresh->isChecked() && m_stack->currentIndex() == static_cast<int>(PageId::Processes))
            refreshProcesses();
    });
    m_procTimer->start(3000);

    refreshProcesses();
    return page;
}

void MainWindow::refreshProcesses() {
    const QString filter = procSearch->text().trimmed();

    // Preserve selection (by PID) and sort across the rebuild.
    int selectedPid = -1;
    if (procTable->currentRow() >= 0)
        if (auto *item = procTable->item(procTable->currentRow(), 0))
            selectedPid = item->text().toInt();

    procTable->setSortingEnabled(false);
    procTable->setRowCount(0);

    for (const ProcessInfo &p : SystemMonitor::listProcesses()) {
        if (!filter.isEmpty() &&
            !p.name.contains(filter, Qt::CaseInsensitive) &&
            !QString::number(p.pid).contains(filter))
            continue;

        const int row = procTable->rowCount();
        procTable->insertRow(row);

        auto *pidItem = new QTableWidgetItem;
        pidItem->setData(Qt::DisplayRole, p.pid);            // int → numeric sort
        auto *memItem = new QTableWidgetItem;
        memItem->setData(Qt::DisplayRole, qRound(p.memMB));  // MB, numeric sort
        memItem->setText(QString("%1 MB").arg(qRound(p.memMB)));
        auto *thrItem = new QTableWidgetItem;
        thrItem->setData(Qt::DisplayRole, p.threads);

        procTable->setItem(row, 0, pidItem);
        procTable->setItem(row, 1, new QTableWidgetItem(p.name));
        procTable->setItem(row, 2, new QTableWidgetItem(SystemMonitor::stateDescription(p.state)));
        procTable->setItem(row, 3, memItem);
        procTable->setItem(row, 4, thrItem);

        if (p.pid == selectedPid)
            procTable->selectRow(row);
    }
    procTable->setSortingEnabled(true);
}

void MainWindow::signalSelectedProcess(int sig, const QString &actionLabel) {
    const int row = procTable->currentRow();
    if (row < 0) {
        addLog("Select a process first.");
        return;
    }
    const int pid = procTable->item(row, 0)->text().toInt();
    const QString name = procTable->item(row, 1)->text();

    const auto reply = QMessageBox::question(this, "Confirm " + actionLabel,
        QString("%1 process \"%2\" (PID %3)?")
            .arg(actionLabel.left(1).toUpper() + actionLabel.mid(1), name).arg(pid),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    if (SystemMonitor::sendSignal(pid, sig))
        addLog(QString("✓ Sent %1 to \"%2\" (PID %3).").arg(actionLabel, name).arg(pid));
    else
        addLog(QString("✗ Failed to %1 \"%2\" (PID %3) — permission denied? Try running with elevated rights.")
                   .arg(actionLabel, name).arg(pid));
    refreshProcesses();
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
    methodCombo->addItems({"GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS", "HEAD"});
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

    strategyCombo = new QComboBox(page);
    strategyCombo->addItems({"Constant", "Ramp-Up", "Spike", "Stress-to-Failure", "Soak"});
    rampUpSpin = new QSpinBox(page);
    rampUpSpin->setRange(0, 3600);
    rampUpSpin->setValue(0);
    rampUpSpin->setSuffix(" s");
    rampUpSpin->setToolTip("Seconds to reach full load (used by Ramp-Up and Spike).");

    form->addRow("Endpoint URL", endpointEdit);
    form->addRow("HTTP Method", methodCombo);
    form->addRow("Worker Threads", threadCountSpin);
    form->addRow("Concurrent Users", userCountSpin);
    form->addRow("Target Load Rate", loadSpin);
    form->addRow("Test Duration", durationSpin);
    form->addRow("Load Strategy", strategyCombo);
    form->addRow("Ramp-Up / Spike Window", rampUpSpin);

    outer->addWidget(card);
    outer->addStretch();
    return page;
}

// --- Routes page (multi-endpoint scenario) -------------------------------
QWidget *MainWindow::createRoutesPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);

    useRoutesCheck = new QCheckBox("Use these routes for the load test (weighted traffic distribution)", page);
    layout->addWidget(useRoutesCheck);

    routesTable = new QTableWidget(0, 4, page);
    routesTable->setHorizontalHeaderLabels({"Name", "Method", "URL", "Weight"});
    QHeaderView *rh = routesTable->horizontalHeader();
    rh->setSectionResizeMode(0, QHeaderView::Interactive);
    rh->setSectionResizeMode(1, QHeaderView::Fixed);
    rh->setSectionResizeMode(2, QHeaderView::Stretch);
    rh->setSectionResizeMode(3, QHeaderView::Fixed);
    routesTable->setColumnWidth(0, 160);
    routesTable->setColumnWidth(1, 120);
    routesTable->setColumnWidth(3, 80);
    // Give rows enough height so the embedded method combo isn't clipped.
    routesTable->verticalHeader()->setDefaultSectionSize(40);
    routesTable->verticalHeader()->setVisible(false);
    routesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    routesTable->setAlternatingRowColors(true);
    layout->addWidget(routesTable, 1);

    QHBoxLayout *actions = new QHBoxLayout();
    QPushButton *addRoute = new QPushButton("+ Add Route", page);
    addRoute->setObjectName("addFieldButton");
    QPushButton *removeRoute = new QPushButton("Remove Selected", page);
    QPushButton *importBtn = new QPushButton("⬆ Import Scenario…", page);
    QPushButton *exportBtn = new QPushButton("⬇ Export Scenario…", page);

    connect(addRoute, &QPushButton::clicked, this, [this]() { addRouteRow(); });
    connect(removeRoute, &QPushButton::clicked, this, [this]() {
        const int row = routesTable->currentRow();
        if (row >= 0) routesTable->removeRow(row);
    });
    connect(importBtn, &QPushButton::clicked, this, &MainWindow::importScenario);
    connect(exportBtn, &QPushButton::clicked, this, &MainWindow::exportScenario);

    actions->addWidget(addRoute);
    actions->addWidget(removeRoute);
    actions->addStretch();
    actions->addWidget(importBtn);
    actions->addWidget(exportBtn);
    layout->addLayout(actions);

    // Seed with one example route.
    addRouteRow("Fetch Data", "GET", "http://localhost:8080/api/data", 70);
    return page;
}

// --- Network page (virtual network / source-IP binding) ------------------
QWidget *MainWindow::createNetworkPage() {
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(16);

    // --- Binding configuration card ---
    auto *bindCard = new QFrame(page);
    bindCard->setObjectName("card");
    auto *bindLayout = new QVBoxLayout(bindCard);
    bindLayout->setContentsMargins(20, 20, 20, 20);

    QLabel *bindTitle = new QLabel("SOURCE-IP BINDING", bindCard);
    bindTitle->setObjectName("panelTitle");
    bindLayout->addWidget(bindTitle);

    bindEnabledCheck = new QCheckBox("Emit each request from a selected source IP (owned by this host)", bindCard);
    bindLayout->addWidget(bindEnabledCheck);

    QFormLayout *bindForm = new QFormLayout();
    bindForm->setHorizontalSpacing(24);
    bindForm->setVerticalSpacing(12);
    netModeCombo = new QComboBox(bindCard);
    netModeCombo->addItems({"Host", "Bridged", "Internal"});
    netModeCombo->setToolTip("Host: use existing host IPs.\n"
                             "Bridged: macvlan with its own DHCP IP on your LAN.\n"
                             "Internal: secondary IP aliases (optionally NAT'd for egress).");
    rotationCombo = new QComboBox(bindCard);
    rotationCombo->addItems({"Round-robin", "Random"});
    bindForm->addRow("Network Mode", netModeCombo);
    bindForm->addRow("IP Rotation", rotationCombo);
    bindLayout->addLayout(bindForm);

    QLabel *ipLabel = new QLabel("Source IPs (tick the ones to emit traffic from):", bindCard);
    ipLabel->setObjectName("sectionLabel");
    bindLayout->addWidget(ipLabel);

    sourceIpList = new QListWidget(bindCard);
    sourceIpList->setMinimumHeight(140);
    bindLayout->addWidget(sourceIpList);

    QPushButton *refreshIps = new QPushButton("↻ Refresh IPs", bindCard);
    bindLayout->addWidget(refreshIps, 0, Qt::AlignLeft);
    connect(refreshIps, &QPushButton::clicked, this, &MainWindow::refreshSourceIps);

    layout->addWidget(bindCard);

    // --- Virtual interface provisioning card (privileged) ---
    QFrame *provCard = new QFrame(page);
    provCard->setObjectName("card");
    QVBoxLayout *provLayout = new QVBoxLayout(provCard);
    provLayout->setContentsMargins(20, 20, 20, 20);

    QLabel *provTitle = new QLabel("VIRTUAL INTERFACES  (root via pkexec)", provCard);
    provTitle->setObjectName("panelTitle");
    provLayout->addWidget(provTitle);

    netHelperLabel = new QLabel(provCard);
    netHelperLabel->setObjectName("infoKey");
    netHelperLabel->setWordWrap(true);
    provLayout->addWidget(netHelperLabel);

    QFormLayout *provForm = new QFormLayout();
    provForm->setHorizontalSpacing(24);
    provForm->setVerticalSpacing(12);
    ifaceCombo = new QComboBox(provCard);
    ifaceCombo->addItems(NetworkManager::physicalInterfaces());
    provForm->addRow("Parent Interface", ifaceCombo);

    macvlanNameEdit = new QLineEdit("pl_mv0", provCard);
    QPushButton *makeMacvlan = new QPushButton("Bridged: create macvlan + DHCP", provCard);
    QHBoxLayout *mvRow = new QHBoxLayout();
    mvRow->addWidget(macvlanNameEdit, 1);
    mvRow->addWidget(makeMacvlan);
    provForm->addRow("macvlan Name", mvRow);

    aliasCidrEdit = new QLineEdit("10.77.0.10/24", provCard);
    auto addAlias = new QPushButton("Internal: add IP alias", provCard);
    auto enableNat = new QPushButton("Enable NAT egress", provCard);
    auto aliasRow = new QHBoxLayout();
    aliasRow->addWidget(aliasCidrEdit, 1);
    aliasRow->addWidget(addAlias);
    aliasRow->addWidget(enableNat);
    provForm->addRow("Alias CIDR", aliasRow);
    provLayout->addLayout(provForm);

    QPushButton *teardown = new QPushButton("⨯ Tear down everything created", provCard);
    teardown->setObjectName("stopButton");
    provLayout->addWidget(teardown, 0, Qt::AlignLeft);

    connect(makeMacvlan, &QPushButton::clicked, this, [this]() {
        m_netManager->createMacvlan(ifaceCombo->currentText(), macvlanNameEdit->text().trimmed());
    });
    connect(addAlias, &QPushButton::clicked, this, [this]() {
        m_netManager->addAlias(ifaceCombo->currentText(), aliasCidrEdit->text().trimmed());
    });
    connect(enableNat, &QPushButton::clicked, this, [this]() {
        m_netManager->enableNat(ifaceCombo->currentText(), aliasCidrEdit->text().trimmed());
    });
    connect(teardown, &QPushButton::clicked, this, [this]() { m_netManager->teardownAll(); });

    layout->addWidget(provCard);
    layout->addStretch();

    scroll->setWidget(page);

    refreshSourceIps();
    const QString helper = NetworkManager::privilegeHelper();
    netHelperLabel->setText(helper.isEmpty()
        ? "⚠ No pkexec/sudo found — virtual-interface provisioning is unavailable. "
          "You can still bind to IPs the host already has."
        : QString("Privileged steps run via '%1'. All addresses stay owned by this host — "
                  "no source-address spoofing.").arg(helper));
    return scroll;
}

void MainWindow::refreshSourceIps() {
    if (!sourceIpList) return;
    // Preserve currently-checked IPs across a refresh.
    QStringList checked;
    for (int i = 0; i < sourceIpList->count(); ++i)
        if (sourceIpList->item(i)->checkState() == Qt::Checked)
            checked << sourceIpList->item(i)->text();

    sourceIpList->clear();
    for (const QString &ip : NetworkManager::localIPv4(true)) {
        auto *item = new QListWidgetItem(ip, sourceIpList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(checked.contains(ip) ? Qt::Checked : Qt::Unchecked);
    }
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
    reqMethod->addItems({"GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS", "HEAD"});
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
    bodyTypeCombo->addItems({"None", "JSON", "Raw Text", "Form URL-Encoded",
                             "Multipart Form", "Binary File"});
    bodyTypeCombo->setCurrentText("JSON");
    bodyTypeCombo->setFixedWidth(200);
    bodyLayout->addWidget(bodyTypeCombo, 0, Qt::AlignLeft);

    bodyStack = new QStackedWidget(bodyTab);

    // [0] Text editor (None / JSON / Raw / Form URL-Encoded).
    payloadEdit = new QTextEdit(bodyTab);
    payloadEdit->setPlaceholderText("{\n  \"key\": \"value\"\n}");
    payloadEdit->setObjectName("codeEditor");
    bodyStack->addWidget(payloadEdit);

    // [1] Multipart form-data: text fields + file attachments.
    QWidget *multipartPage = new QWidget(bodyTab);
    QVBoxLayout *mpLayout = new QVBoxLayout(multipartPage);
    mpLayout->setContentsMargins(0, 0, 0, 0);
    multipartFields = new UiComponents::KeyValueList("Form Fields", multipartPage);
    fileAttachList = new UiComponents::FileAttachmentList(multipartPage);
    mpLayout->addWidget(multipartFields, 1);
    mpLayout->addWidget(fileAttachList, 1);
    bodyStack->addWidget(multipartPage);

    // [2] Binary file: single file picker.
    QWidget *binaryPage = new QWidget(bodyTab);
    QHBoxLayout *binLayout = new QHBoxLayout(binaryPage);
    binLayout->setContentsMargins(0, 0, 0, 0);
    binaryPathEdit = new QLineEdit(binaryPage);
    binaryPathEdit->setPlaceholderText("No file selected — the raw file bytes are sent as the body");
    binaryPathEdit->setReadOnly(true);
    QPushButton *binBrowse = new QPushButton("Browse…", binaryPage);
    binBrowse->setObjectName("addFieldButton");
    connect(binBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, "Choose file to upload");
        if (!path.isEmpty()) binaryPathEdit->setText(path);
    });
    binLayout->addWidget(binaryPathEdit, 1);
    binLayout->addWidget(binBrowse);
    QWidget *binaryWrap = new QWidget(bodyTab);
    QVBoxLayout *binWrap = new QVBoxLayout(binaryWrap);
    binWrap->setContentsMargins(0, 0, 0, 0);
    binWrap->addWidget(binaryPage);
    binWrap->addStretch();
    bodyStack->addWidget(binaryWrap);

    bodyLayout->addWidget(bodyStack, 1);

    auto updateBodyStack = [this](const QString &type) {
        if (type == "Multipart Form")      bodyStack->setCurrentIndex(1);
        else if (type == "Binary File")    bodyStack->setCurrentIndex(2);
        else                               bodyStack->setCurrentIndex(0);
    };
    connect(bodyTypeCombo, &QComboBox::currentTextChanged, this, updateBodyStack);
    updateBodyStack(bodyTypeCombo->currentText());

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

    // Body / Response Headers / Request Headers tabs.
    QTabWidget *respTabs = new QTabWidget(respCard);

    respBodyEdit = new QTextEdit(respCard);
    respBodyEdit->setReadOnly(true);
    respBodyEdit->setObjectName("codeEditor");
    respBodyEdit->setMinimumHeight(150);
    respBodyEdit->setPlaceholderText("Response body will appear here after you press Send.");
    respTabs->addTab(respBodyEdit, "Body");

    respHeadersEdit = new QTextEdit(respCard);
    respHeadersEdit->setReadOnly(true);
    respHeadersEdit->setObjectName("codeEditor");
    respHeadersEdit->setPlaceholderText("Response headers will appear here after you press Send.");
    respTabs->addTab(respHeadersEdit, "Response Headers");

    reqHeadersEdit = new QTextEdit(respCard);
    reqHeadersEdit->setReadOnly(true);
    reqHeadersEdit->setObjectName("codeEditor");
    reqHeadersEdit->setPlaceholderText("The headers sent with the request will appear here.");
    respTabs->addTab(reqHeadersEdit, "Request Headers");

    respLayout->addWidget(respTabs);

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

    QHBoxLayout *actions = new QHBoxLayout();
    QPushButton *clearResults = new QPushButton("Clear History", page);
    QPushButton *exportCsv = new QPushButton("Export CSV…", page);
    connect(clearResults, &QPushButton::clicked, this, [this]() { resultsTable->setRowCount(0); });
    connect(exportCsv, &QPushButton::clicked, this, &MainWindow::exportResultsCsv);
    actions->addWidget(clearResults);
    actions->addWidget(exportCsv);
    actions->addStretch();

    layout->addWidget(resultsTable, 1);
    layout->addLayout(actions);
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

    for (auto *gauge : {cpuGauge, memGauge, diskGauge, errGauge}) {
        if (!gauge) continue;
        gauge->setDark(m_isDarkMode);
    }
    if (cpuGauge) cpuGauge->setAccent(PL_ACCENT_BLUE);
    if (memGauge) memGauge->setAccent(m_accent);
    if (diskGauge) diskGauge->setAccent(PL_ACCENT_PURPLE);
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
    config.threadCount = threadCountSpin->value();
    config.userCount = userCountSpin->value();
    config.loadRate = loadSpin->value();
    config.duration = durationSpin->value();
    config.strategy = strategyCombo->currentText();
    config.rampUp = rampUpSpin->value();
    config.headers = headersList->items();
    config.authType = authTypeCombo->currentText();
    config.authUser = authUserEdit->text();
    config.authPass = authPassEdit->text();
    config.authToken = authTokenEdit->text();

    // Single-endpoint request definition.
    RequestSpec &req = config.request;
    req.name = "Primary";
    req.url = endpointEdit->text();
    req.method = methodCombo->currentText();
    req.bodyType = bodyTypeCombo->currentText();
    if (req.bodyType == "Multipart Form") {
        req.formFields = multipartFields->items();
        for (const auto &f : fileAttachList->items())
            req.files.append(FileAttachment{f.first, f.second});
    } else if (req.bodyType == "Binary File") {
        req.filePath = binaryPathEdit->text();
    } else if (req.bodyType != "None") {
        req.payload = payloadEdit->toPlainText();
    }

    // Optional multi-endpoint scenario.
    if (useRoutesCheck->isChecked()) {
        for (int r = 0; r < routesTable->rowCount(); ++r) {
            RequestSpec route;
            if (auto *nameItem = routesTable->item(r, 0))
                route.name = nameItem->text();
            if (auto *mc = qobject_cast<QComboBox *>(routesTable->cellWidget(r, 1)))
                route.method = mc->currentText();
            if (auto *urlItem = routesTable->item(r, 2)) {
                route.url = urlItem->text();
                route.payload = urlItem->data(Qt::UserRole).toString();
                const QString bt = urlItem->data(Qt::UserRole + 1).toString();
                route.bodyType = bt.isEmpty() ? QStringLiteral("None") : bt;
            }
            if (auto *wItem = routesTable->item(r, 3))
                route.weight = qMax(1, wItem->text().toInt());
            if (!route.url.isEmpty())
                config.routes.append(route);
        }
    }

    // Virtual-network / source-IP binding.
    config.network.bindEnabled = bindEnabledCheck->isChecked();
    config.network.mode = netModeCombo->currentText();
    config.network.rotation = rotationCombo->currentText();
    for (int i = 0; i < sourceIpList->count(); ++i)
        if (sourceIpList->item(i)->checkState() == Qt::Checked)
            config.network.sourceIps << sourceIpList->item(i)->text();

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

    const auto formatHeaders = [](const QList<QPair<QString, QString>> &headers) {
        if (headers.isEmpty()) return QStringLiteral("(none)");
        QString out;
        for (const auto &h : headers)
            out += h.first + ": " + h.second + "\n";
        return out;
    };
    respHeadersEdit->setPlainText(formatHeaders(resp.responseHeaders));
    reqHeadersEdit->setPlainText(formatHeaders(resp.requestHeaders));
}

void MainWindow::onTestFinished() {
    startButton->setEnabled(true);
    stopButton->setEnabled(false);
    statusLabel->setText("● Ready");
    statusLabel->setStyleSheet(QString("color: %1; padding-left: 8px;").arg(m_palette.textMuted));

    // Append a row to the Results history table.
    const int row = resultsTable->rowCount();
    resultsTable->insertRow(row);
    const QString endpointLabel = m_lastConfig.routes.isEmpty()
        ? m_lastConfig.request.url
        : QString("Scenario · %1 routes").arg(m_lastConfig.routes.size());
    const QString methodLabel = m_lastConfig.routes.isEmpty()
        ? m_lastConfig.request.method
        : QStringLiteral("MIXED");
    const QStringList cells = {
        QDateTime::currentDateTime().toString("hh:mm:ss"),
        endpointLabel,
        methodLabel,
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
    m_metricCards["p50"]->setValue(QString::number(m.p50Latency, 'f', 0) + " ms");
    m_metricCards["p95"]->setValue(QString::number(m.p95Latency, 'f', 0) + " ms");
    m_metricCards["p99"]->setValue(QString::number(m.p99Latency, 'f', 0) + " ms");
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
    diskGauge->setValue(snap.diskPercent);
    diskGauge->setCaption(QString("%1 / %2 GB")
                              .arg(qRound(snap.diskUsedGB))
                              .arg(qRound(snap.diskTotalGB)));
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

void MainWindow::exportResultsCsv() {
    const QString path = QFileDialog::getSaveFileName(this, "Export Results",
                                                      "performancelab-results.csv", "CSV Files (*.csv)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;

    QTextStream out(&file);
    // Header row.
    QStringList headers;
    for (int c = 0; c < resultsTable->columnCount(); ++c)
        headers << resultsTable->horizontalHeaderItem(c)->text();
    out << headers.join(',') << '\n';

    // Data rows (quote each cell to stay CSV-safe).
    for (int r = 0; r < resultsTable->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < resultsTable->columnCount(); ++c) {
            const QTableWidgetItem *item = resultsTable->item(r, c);
            QString text = item ? item->text() : QString();
            text.replace('"', "\"\"");
            cells << '"' + text + '"';
        }
        out << cells.join(',') << '\n';
    }
    addLog("Results exported to " + path);
}

// --- Routes & scenario import/export -------------------------------------
void MainWindow::addRouteRow(const QString &name, const QString &method,
                             const QString &url, int weight) {
    const int row = routesTable->rowCount();
    routesTable->insertRow(row);
    routesTable->setItem(row, 0, new QTableWidgetItem(name));

    auto *methodCell = new QComboBox(routesTable);
    methodCell->addItems({"GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS", "HEAD"});
    methodCell->setCurrentText(method);
    routesTable->setCellWidget(row, 1, methodCell);

    routesTable->setItem(row, 2, new QTableWidgetItem(url));
    routesTable->setItem(row, 3, new QTableWidgetItem(QString::number(weight)));
}

// Parses scenario duration strings like "30m", "5m", "90s", "2h", or "60".
static int parseDurationSeconds(const QString &raw) {
    const QString t = raw.trimmed();
    if (t.isEmpty()) return 0;
    if (t.back().isDigit()) return t.toInt();
    bool ok = false;
    const double num = t.left(t.size() - 1).toDouble(&ok);
    if (!ok) return 0;
    switch (t.back().toLower().toLatin1()) {
        case 'h': return static_cast<int>(num * 3600);
        case 'm': return static_cast<int>(num * 60);
        case 's': return static_cast<int>(num);
        default:  return static_cast<int>(num);
    }
}

void MainWindow::importScenario() {
    const QString path = QFileDialog::getOpenFileName(this, "Import Scenario",
                                                      QString(), "JSON Files (*.json);;All Files (*)");
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Import Scenario", "Could not open the selected file.");
        return;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        QMessageBox::warning(this, "Import Scenario",
                             "Invalid scenario JSON: " + err.errorString());
        return;
    }
    const QJsonObject root = doc.object();

    if (root.contains("virtualUsers"))
        userCountSpin->setValue(root.value("virtualUsers").toInt(userCountSpin->value()));
    if (root.contains("duration"))
        durationSpin->setValue(parseDurationSeconds(root.value("duration").toString()));
    if (root.contains("rampUp")) {
        const int ramp = parseDurationSeconds(root.value("rampUp").toString());
        rampUpSpin->setValue(ramp);
        if (ramp > 0) strategyCombo->setCurrentText("Ramp-Up");
    }
    if (root.contains("strategy")) {
        const QString s = root.value("strategy").toString();
        const int idx = strategyCombo->findText(s, Qt::MatchFixedString);
        if (idx >= 0) strategyCombo->setCurrentIndex(idx);
    }

    // Auth block (best-effort mapping onto the Authorization tab).
    const QJsonObject auth = root.value("auth").toObject();
    if (!auth.isEmpty()) {
        const QString type = auth.value("type").toString().toLower();
        if (type == "jwt" || type == "bearer") authTypeCombo->setCurrentText("Bearer Token");
        else if (type == "basic")              authTypeCombo->setCurrentText("Basic Auth");
        if (auth.contains("token")) authTokenEdit->setText(auth.value("token").toString());
    }

    // Endpoints become weighted routes.
    const QJsonArray endpoints = root.value("endpoints").toArray();
    if (!endpoints.isEmpty()) {
        routesTable->setRowCount(0);
        for (const QJsonValue &v : endpoints) {
            const QJsonObject ep = v.toObject();
            const QString name   = ep.value("name").toString();
            const QString method = ep.value("method").toString("GET");
            const QString url    = ep.value("url").toString();
            const int weight     = ep.value("weight").toInt(1);
            addRouteRow(name, method, url, weight);

            // Stash an optional body on the URL cell for round-tripping.
            if (ep.contains("body")) {
                const QJsonValue body = ep.value("body");
                QString bodyStr;
                if (body.isObject())
                    bodyStr = QString::fromUtf8(QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact));
                else if (body.isArray())
                    bodyStr = QString::fromUtf8(QJsonDocument(body.toArray()).toJson(QJsonDocument::Compact));
                else
                    bodyStr = body.toString();

                if (auto *urlItem = routesTable->item(routesTable->rowCount() - 1, 2)) {
                    urlItem->setData(Qt::UserRole, bodyStr);
                    urlItem->setData(Qt::UserRole + 1, QStringLiteral("JSON"));
                }
            }
        }
        useRoutesCheck->setChecked(true);
        navigateTo(PageId::Routes);
    }

    addLog(QString("⬆ Imported scenario \"%1\" (%2 endpoints) from %3")
               .arg(root.value("name").toString("scenario"))
               .arg(endpoints.size()).arg(path));
}

void MainWindow::exportScenario() {
    const QString path = QFileDialog::getSaveFileName(this, "Export Scenario",
                                                      "scenario.json", "JSON Files (*.json)");
    if (path.isEmpty()) return;

    const TestConfig cfg = collectConfig();

    QJsonObject root;
    root["name"] = "PerformanceLab Scenario";
    root["virtualUsers"] = cfg.userCount;
    root["duration"] = QString::number(cfg.duration) + "s";
    root["rampUp"] = QString::number(cfg.rampUp) + "s";
    root["strategy"] = cfg.strategy;

    QJsonArray endpoints;
    const QVector<RequestSpec> specs = cfg.routes.isEmpty()
        ? QVector<RequestSpec>{cfg.request} : cfg.routes;
    for (const RequestSpec &spec : specs) {
        QJsonObject ep;
        ep["name"]   = spec.name;
        ep["method"] = spec.method;
        ep["url"]    = spec.url;
        ep["weight"] = spec.weight;
        if (!spec.payload.isEmpty()) {
            const QJsonDocument bodyDoc = QJsonDocument::fromJson(spec.payload.toUtf8());
            ep["body"] = bodyDoc.isNull() ? QJsonValue(spec.payload)
                                          : (bodyDoc.isArray() ? QJsonValue(bodyDoc.array())
                                                               : QJsonValue(bodyDoc.object()));
        }
        endpoints.append(ep);
    }
    root["endpoints"] = endpoints;

    if (cfg.authType == "Bearer Token") {
        QJsonObject auth;
        auth["type"] = "jwt";
        auth["token"] = cfg.authToken;
        root["auth"] = auth;
    } else if (cfg.authType == "Basic Auth") {
        QJsonObject auth;
        auth["type"] = "basic";
        root["auth"] = auth;
    }

    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        addLog("⬇ Scenario exported to " + path);
    }
}
