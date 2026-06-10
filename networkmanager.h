#ifndef NETWORKMANAGER_H
#define NETWORKMANAGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

class QProcess;

// Orchestrates the host-side virtual networking that backs the three modes.
// Everything here operates on IPs the host genuinely owns:
//   • Internal  — secondary IP alias(es) on an interface (+ optional NAT egress)
//   • Bridged   — a macvlan sub-interface that gets its own MAC + DHCP lease
//   • Host      — no virtual IPs; bind to the host's existing addresses
//
// Privileged steps are run through pkexec (falling back to sudo) so the user
// explicitly authorises each change. Created resources are tracked for teardown.
class NetworkManager : public QObject {
    Q_OBJECT
public:
    explicit NetworkManager(QObject *parent = nullptr);
    ~NetworkManager() override;

    // Enumeration (no privileges required).
    static QStringList localIPv4(bool includeLoopback = false);
    static QStringList physicalInterfaces();

    // Whether a privilege-escalation helper is available.
    static bool privilegeHelperAvailable();
    static QString privilegeHelper(); // "pkexec" or "sudo" or ""

    // Privileged operations (async; results stream via log()/commandFinished()).
    void addAlias(const QString &iface, const QString &cidr);          // ip addr add
    void removeAlias(const QString &iface, const QString &cidr);       // ip addr del
    void createMacvlan(const QString &parent, const QString &name);    // macvlan + up + DHCP
    void removeLink(const QString &name);                              // ip link del
    void enableNat(const QString &outIface, const QString &srcCidr);   // iptables MASQUERADE

    void teardownAll(); // best-effort removal of everything we created

signals:
    void log(const QString &message);
    void sourcesChanged();

private:
    void run(const QString &description, const QStringList &argv, bool privileged);

    struct Created { QString type; QStringList removeArgv; QString label; };
    QVector<Created> m_created;
};

#endif // NETWORKMANAGER_H
