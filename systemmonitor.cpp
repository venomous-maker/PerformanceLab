#include "systemmonitor.h"
#include <QFile>
#include <QTextStream>
#include <QSysInfo>
#include <QThread>
#include <QDir>
#include <QRegularExpression>

SystemMonitor::SystemMonitor(QObject *parent)
    : QObject(parent), m_timer(new QTimer(this)) {
    connect(m_timer, &QTimer::timeout, this, &SystemMonitor::poll);
}

void SystemMonitor::start(int intervalMs) {
    readCpuPercent(); // prime the CPU delta baseline
    poll();
    m_timer->start(intervalMs);
}

void SystemMonitor::stop() {
    m_timer->stop();
}

void SystemMonitor::poll() {
    SystemSnapshot snap;
    snap.cpuPercent = readCpuPercent();
    readMemory(snap);
    snap.uptimeSec = readUptime();
    snap.processCount = readProcessCount();
    emit snapshotReady(snap);
}

double SystemMonitor::readCpuPercent() {
    QFile file("/proc/stat");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 0.0;

    QTextStream in(&file);
    const QString line = in.readLine(); // first line: aggregate cpu
    const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    if (parts.size() < 5 || parts.first() != "cpu")
        return 0.0;

    quint64 total = 0;
    quint64 idle = 0;
    for (int i = 1; i < parts.size(); ++i) {
        const quint64 v = parts.at(i).toULongLong();
        total += v;
        if (i == 4 || i == 5) // idle + iowait
            idle += v;
    }

    const quint64 totalDelta = total - m_lastTotal;
    const quint64 idleDelta = idle - m_lastIdle;
    m_lastTotal = total;
    m_lastIdle = idle;

    if (totalDelta == 0)
        return 0.0;

    const double usage = (1.0 - static_cast<double>(idleDelta) / totalDelta) * 100.0;
    return qBound(0.0, usage, 100.0);
}

void SystemMonitor::readMemory(SystemSnapshot &snap) {
    QFile file("/proc/meminfo");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    double memTotal = 0, memAvailable = 0, swapTotal = 0, swapFree = 0;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine();
        const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (parts.size() < 2) continue;
        const double kb = parts.at(1).toDouble();
        if (parts.at(0) == "MemTotal:")          memTotal = kb;
        else if (parts.at(0) == "MemAvailable:") memAvailable = kb;
        else if (parts.at(0) == "SwapTotal:")    swapTotal = kb;
        else if (parts.at(0) == "SwapFree:")     swapFree = kb;
    }

    snap.memTotalMB = memTotal / 1024.0;
    snap.memUsedMB = (memTotal - memAvailable) / 1024.0;
    snap.memPercent = memTotal > 0 ? (1.0 - memAvailable / memTotal) * 100.0 : 0.0;

    snap.swapTotalMB = swapTotal / 1024.0;
    snap.swapUsedMB = (swapTotal - swapFree) / 1024.0;
    snap.swapPercent = swapTotal > 0 ? (1.0 - swapFree / swapTotal) * 100.0 : 0.0;
}

qint64 SystemMonitor::readUptime() {
    QFile file("/proc/uptime");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 0;
    QTextStream in(&file);
    const QString first = in.readLine().split(' ').value(0);
    return static_cast<qint64>(first.toDouble());
}

int SystemMonitor::readProcessCount() {
    QDir proc("/proc");
    int count = 0;
    const auto entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : entries) {
        bool ok = false;
        name.toInt(&ok);
        if (ok) ++count;
    }
    return count;
}

QString SystemMonitor::hostName() const {
    return QSysInfo::machineHostName();
}

QString SystemMonitor::osName() const {
    return QSysInfo::prettyProductName();
}

QString SystemMonitor::kernelVersion() const {
    return QSysInfo::kernelType() + " " + QSysInfo::kernelVersion();
}

QString SystemMonitor::cpuModel() const {
    QFile file("/proc/cpuinfo");
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        while (!in.atEnd()) {
            const QString line = in.readLine();
            if (line.startsWith("model name")) {
                const int idx = line.indexOf(':');
                if (idx >= 0)
                    return line.mid(idx + 1).trimmed();
            }
        }
    }
    return QSysInfo::currentCpuArchitecture();
}

QString SystemMonitor::architecture() const {
    return QSysInfo::currentCpuArchitecture();
}

int SystemMonitor::cpuCores() const {
    return QThread::idealThreadCount();
}

QString SystemMonitor::formatUptime(qint64 seconds) {
    const qint64 days = seconds / 86400;
    const qint64 hours = (seconds % 86400) / 3600;
    const qint64 mins = (seconds % 3600) / 60;
    QString result;
    if (days > 0) result += QString("%1d ").arg(days);
    result += QString("%1h %2m").arg(hours).arg(mins);
    return result;
}
