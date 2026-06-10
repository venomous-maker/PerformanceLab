#include "networkmanager.h"
#include <QProcess>
#include <QNetworkInterface>
#include <QStandardPaths>

NetworkManager::NetworkManager(QObject *parent) : QObject(parent) {}

NetworkManager::~NetworkManager() = default;

QStringList NetworkManager::localIPv4(bool includeLoopback) {
    QStringList out;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp)) continue;
        if (!includeLoopback && (flags & QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol) {
                const QString s = ip.toString();
                if (!out.contains(s)) out << s;
            }
        }
    }
    return out;
}

QStringList NetworkManager::physicalInterfaces() {
    QStringList out;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (flags & QNetworkInterface::IsLoopBack) continue;
        if (!(flags & QNetworkInterface::IsUp)) continue;
        out << iface.name();
    }
    return out;
}

QString NetworkManager::privilegeHelper() {
    if (!QStandardPaths::findExecutable("pkexec").isEmpty()) return "pkexec";
    if (!QStandardPaths::findExecutable("sudo").isEmpty())   return "sudo";
    return {};
}

bool NetworkManager::privilegeHelperAvailable() {
    return !privilegeHelper().isEmpty();
}

void NetworkManager::run(const QString &description, const QStringList &argv, bool privileged) {
    if (argv.isEmpty()) return;

    QString program = argv.first();
    QStringList args = argv.mid(1);

    if (privileged) {
        const QString helper = privilegeHelper();
        if (helper.isEmpty()) {
            emit log("✗ No pkexec/sudo available — cannot run privileged: " + argv.join(' '));
            return;
        }
        args.prepend(program);
        program = helper;
    }

    emit log(QString("⚙ %1  →  %2 %3").arg(description, program, args.join(' ')));

    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QString out = QString::fromUtf8(proc->readAll()).trimmed();
        if (!out.isEmpty()) emit log("  " + out);
    });
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, proc, description](int code, QProcess::ExitStatus) {
        emit log(QString("%1 %2 (exit %3)")
                     .arg(code == 0 ? "✓" : "✗", description).arg(code));
        if (code == 0) emit sourcesChanged();
        proc->deleteLater();
    });
    connect(proc, &QProcess::errorOccurred, this, [this, description](QProcess::ProcessError) {
        emit log("✗ Failed to launch: " + description);
    });
    proc->start(program, args);
}

void NetworkManager::addAlias(const QString &iface, const QString &cidr) {
    run("Add IP alias " + cidr, {"ip", "addr", "add", cidr, "dev", iface}, true);
    m_created.push_back({"alias", {"ip", "addr", "del", cidr, "dev", iface}, cidr + " on " + iface});
}

void NetworkManager::removeAlias(const QString &iface, const QString &cidr) {
    run("Remove IP alias " + cidr, {"ip", "addr", "del", cidr, "dev", iface}, true);
}

void NetworkManager::createMacvlan(const QString &parent, const QString &name) {
    run("Create macvlan " + name,
        {"ip", "link", "add", name, "link", parent, "type", "macvlan", "mode", "bridge"}, true);
    run("Bring up " + name, {"ip", "link", "set", name, "up"}, true);
    // Obtain a real DHCP lease on the LAN for the new interface.
    run("DHCP on " + name, {"dhclient", "-v", name}, true);
    m_created.push_back({"macvlan", {"ip", "link", "del", name}, "macvlan " + name});
}

void NetworkManager::removeLink(const QString &name) {
    run("Remove link " + name, {"ip", "link", "del", name}, true);
}

void NetworkManager::enableNat(const QString &outIface, const QString &srcCidr) {
    run("Enable NAT for " + srcCidr,
        {"iptables", "-t", "nat", "-A", "POSTROUTING", "-s", srcCidr, "-o", outIface, "-j", "MASQUERADE"},
        true);
    m_created.push_back({"nat",
        {"iptables", "-t", "nat", "-D", "POSTROUTING", "-s", srcCidr, "-o", outIface, "-j", "MASQUERADE"},
        "NAT " + srcCidr});
}

void NetworkManager::teardownAll() {
    if (m_created.isEmpty()) {
        emit log("Nothing to tear down.");
        return;
    }
    // Remove in reverse creation order.
    for (int i = m_created.size() - 1; i >= 0; --i)
        run("Teardown " + m_created.at(i).label, m_created.at(i).removeArgv, true);
    m_created.clear();
}
