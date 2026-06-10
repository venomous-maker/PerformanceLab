#include "systemmonitor.h"
#include <QFile>
#include <QTextStream>
#include <QSysInfo>
#include <QThread>
#include <QDir>
#include <QStorageInfo>
#include <QRegularExpression>
#include <csignal>
#include <unistd.h>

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
    readDisk(snap);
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

    // /proc files report size 0, so QTextStream::atEnd() is true up-front and a
    // while(!atEnd()) loop never runs. Read the whole buffer instead.
    const QString content = QString::fromUtf8(file.readAll());

    double memTotal = 0, memAvailable = 0, swapTotal = 0, swapFree = 0;
    const QStringList lines = content.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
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

void SystemMonitor::readDisk(SystemSnapshot &snap) {
    const QStorageInfo root = QStorageInfo::root();
    if (!root.isValid() || !root.isReady()) return;
    const double total = static_cast<double>(root.bytesTotal());
    const double avail = static_cast<double>(root.bytesAvailable());
    const double gb = 1024.0 * 1024.0 * 1024.0;
    snap.diskTotalGB = total / gb;
    snap.diskUsedGB = (total - avail) / gb;
    snap.diskPercent = total > 0 ? (1.0 - avail / total) * 100.0 : 0.0;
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
        const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
        for (const QString &line : lines) {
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

QString SystemMonitor::stateDescription(const QString &state) {
    if (state.isEmpty()) return {};
    switch (state.at(0).toLatin1()) {
        case 'R': return "Running";
        case 'S': return "Sleeping";
        case 'D': return "Uninterruptible";
        case 'Z': return "Zombie";
        case 'T': return "Stopped";
        case 't': return "Tracing stop";
        case 'X': return "Dead";
        case 'I': return "Idle";
        default:  return state;
    }
}

QVector<ProcessInfo> SystemMonitor::listProcesses() {
    QVector<ProcessInfo> out;
    QDir proc("/proc");
    const long pageKB = sysconf(_SC_PAGESIZE) / 1024;

    for (const QString &entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = entry.toInt(&ok);
        if (!ok) continue;

        QFile statFile("/proc/" + entry + "/stat");
        if (!statFile.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        const QString stat = QString::fromUtf8(statFile.readAll());

        // comm (field 2) is wrapped in parens and may contain spaces.
        const int lp = stat.indexOf('(');
        const int rp = stat.lastIndexOf(')');
        if (lp < 0 || rp < lp) continue;

        ProcessInfo info;
        info.pid = pid;
        info.name = stat.mid(lp + 1, rp - lp - 1);

        // Fields after comm: index 0 == state (field 3), index 17 == num_threads (field 20).
        const QStringList rest = stat.mid(rp + 2).split(' ', Qt::SkipEmptyParts);
        if (!rest.isEmpty()) info.state = rest.at(0);
        if (rest.size() > 17) info.threads = rest.at(17).toInt();

        // Resident memory from /proc/<pid>/statm (field 2 = resident pages).
        QFile statmFile("/proc/" + entry + "/statm");
        if (statmFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QStringList m = QString::fromUtf8(statmFile.readAll()).split(' ', Qt::SkipEmptyParts);
            if (m.size() > 1)
                info.memMB = m.at(1).toDouble() * pageKB / 1024.0;
        }
        out.append(info);
    }
    return out;
}

bool SystemMonitor::sendSignal(int pid, int sig) {
    return kill(static_cast<pid_t>(pid), sig) == 0;
}
