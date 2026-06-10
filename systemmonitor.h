#ifndef SYSTEMMONITOR_H
#define SYSTEMMONITOR_H

#include <QObject>
#include <QTimer>
#include <QString>

// Reads real system metrics from /proc and QSysInfo so the Dashboard
// shows live data instead of placeholder values.
struct SystemSnapshot {
    double cpuPercent = 0.0;
    double memPercent = 0.0;
    double memUsedMB = 0.0;
    double memTotalMB = 0.0;
    double swapPercent = 0.0;
    double swapUsedMB = 0.0;
    double swapTotalMB = 0.0;
    qint64 uptimeSec = 0;
    int processCount = 0;
};

class SystemMonitor : public QObject {
    Q_OBJECT
public:
    explicit SystemMonitor(QObject *parent = nullptr);

    void start(int intervalMs = 1500);
    void stop();

    // Static / rarely-changing information.
    QString hostName() const;
    QString osName() const;
    QString kernelVersion() const;
    QString cpuModel() const;
    QString architecture() const;
    int cpuCores() const;

    static QString formatUptime(qint64 seconds);

signals:
    void snapshotReady(const SystemSnapshot &snapshot);

private slots:
    void poll();

private:
    QTimer *m_timer;
    quint64 m_lastTotal = 0;
    quint64 m_lastIdle = 0;

    double readCpuPercent();
    void readMemory(SystemSnapshot &snap);
    qint64 readUptime();
    int readProcessCount();
};

#endif // SYSTEMMONITOR_H
