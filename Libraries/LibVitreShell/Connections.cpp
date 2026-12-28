// SPDX-License-Identifier: BSD-2-Clause
#include "Connections.h"

#include "Launcher.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Connection", text); }

static QString Output(QString const& program, QStringList const& arguments)
{
    if (QStandardPaths::findExecutable(program).isEmpty())
        return {};
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments, QIODevice::ReadOnly);
    process.waitForFinished(5000);
    return QString::fromUtf8(process.readAllStandardOutput());
}

bool Connection::HasManager() { return !QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty(); }

QString Connection::GroupOf(Kind kind)
{
    switch (kind) {
    case Kind::Cable:
    case Kind::Wireless:
        return Tr("LAN or High-Speed Internet");
    case Kind::Private:
        return Tr("Virtual Private Network");
    case Kind::Other:
        break;
    }
    return Tr("Other Connections");
}

QString Connection::State() const
{
    auto const state = isDisabled ? Tr("Disabled") : isConnected ? Tr("Connected") : kind == Kind::Cable ? Tr("Network cable unplugged") : Tr("Not connected");
    return isConnected && isGuarded ? Tr("%1, Firewalled").arg(state) : state;
}

QIcon Connection::Icon() const
{
    auto const part = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    auto const base = part(isConnected ? "connection-on" : "connection-off");
    if (base.isNull())
        return part(isConnected ? "network-workgroup" : "network-offline");
    QIcon icon;
    for (int const size : { 16, 32, 48 }) {
        auto picture = base.pixmap(size, size);
        QPainter painter(&picture);
        auto const add = [&](char const* name) { painter.drawPixmap(0, 0, part(name).pixmap(size, size)); };
        add(kind == Kind::Wireless ? "connection-wireless" : kind == Kind::Private ? "connection-private" : "connection-cable");
        if (isConnected && isGuarded)
            add("connection-guarded");
        if (!isConnected && !isDisabled)
            add("connection-failed");
        painter.end();
        icon.addPixmap(picture);
    }
    return icon;
}

static void RunManager(QStringList const& arguments, QWidget* parent, std::function<void()> then)
{
    auto* process = new QProcess(parent);
    QObject::connect(process, &QProcess::finished, parent, [process, parent, then](int code) {
        process->deleteLater();
        if (code != 0) {
            auto const reason = QString::fromUtf8(process->readAllStandardError()).trimmed();
            QMessageBox::warning(parent, Tr("Network Connections"), reason.isEmpty() ? Tr("The connection could not be changed.") : reason);
        }
        if (then)
            then();
    });
    process->start(QStringLiteral("nmcli"), arguments);
}

void Connection::SetEnabled(bool is, QWidget* parent, std::function<void()> then) const
{
    RunManager({ QStringLiteral("device"), is ? QStringLiteral("connect") : QStringLiteral("disconnect"), adapter }, parent, std::move(then));
}

void Connection::Repair(QWidget* parent, std::function<void()> then) const
{
    RunManager({ QStringLiteral("device"), QStringLiteral("connect"), adapter }, parent, std::move(then));
}

bool Connection::OpenSettings(QWidget* parent, QStringList const& arguments)
{
    for (auto const& command : { QStringList { QStringLiteral("nm-connection-editor") }, { QStringLiteral("systemsettings"), QStringLiteral("kcm_networkmanagement") }, { QStringLiteral("connman-gtk") }, { QStringLiteral("cmst") }, { QStringLiteral("iwgtk") } }) {
        if (!QStandardPaths::findExecutable(command.first()).isEmpty())
            return Launcher::Run(command.first() == QLatin1String("nm-connection-editor") ? command + arguments : command);
    }
    QMessageBox::information(parent, Tr("Network Connections"), Tr("There is no program to change the network here. One of them is nm-connection-editor, for NetworkManager."));
    return false;
}

QList<Connection> ConnectionWatcher::Find()
{
    // What NetworkManager knows, if it is there
    QHash<QString, QString> states, devices;
    for (auto const& line : Output(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-f"), QStringLiteral("DEVICE,STATE"), QStringLiteral("device") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        states[line.section(QLatin1Char(':'), 0, 0)] = line.section(QLatin1Char(':'), 1, 1);
    QString vendor, name;
    for (auto const& line : Output(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-e"), QStringLiteral("no"), QStringLiteral("-f"), QStringLiteral("GENERAL.DEVICE,GENERAL.VENDOR,GENERAL.PRODUCT"), QStringLiteral("device"), QStringLiteral("show") }).split(QLatin1Char('\n'))) {
        auto const value = line.section(QLatin1Char(':'), 1).trimmed();
        if (line.startsWith(QLatin1String("GENERAL.DEVICE:")))
            name = value;
        else if (line.startsWith(QLatin1String("GENERAL.VENDOR:")))
            vendor = value;
        else if (line.startsWith(QLatin1String("GENERAL.PRODUCT:")) && !value.isEmpty())
            devices[name] = value.startsWith(vendor.section(QLatin1Char(' '), 0, 0)) ? value : vendor.section(QLatin1Char(' '), 0, 0) + QLatin1Char(' ') + value;
    }
    bool isGuarded = false;
    for (auto const* service : { "firewalld", "ufw", "nftables", "iptables" })
        isGuarded = isGuarded || Output(QStringLiteral("systemctl"), { QStringLiteral("is-active"), QLatin1String(service) }).trimmed() == QLatin1String("active");

    QList<Connection> all;
    QHash<QString, int> counts;
    for (auto const& adapter : QNetworkInterface::allInterfaces()) {
        if (adapter.flags() & QNetworkInterface::IsLoopBack)
            continue;
        Connection connection;
        connection.adapter = adapter.name();
        bool const isReal = QFileInfo::exists(QStringLiteral("/sys/class/net/%1/device").arg(adapter.name())) || !QFileInfo::exists(QStringLiteral("/sys/class/net"));
        bool const isTunnel = adapter.name().startsWith(QLatin1String("tun")) || adapter.name().startsWith(QLatin1String("wg")) || adapter.name().startsWith(QLatin1String("ppp"));
        connection.kind = adapter.type() == QNetworkInterface::Wifi ? Connection::Kind::Wireless : isTunnel ? Connection::Kind::Private : isReal ? Connection::Kind::Cable : Connection::Kind::Other;
        auto const flags = adapter.flags();
        connection.isConnected = flags & QNetworkInterface::IsUp && flags & QNetworkInterface::IsRunning && !adapter.addressEntries().isEmpty();
        connection.isDisabled = !connection.isConnected && (states.value(adapter.name()) == QLatin1String("disconnected") || !(flags & QNetworkInterface::IsUp));
        connection.isGuarded = isGuarded;
        connection.device = devices.value(adapter.name(), adapter.name());
        auto const title = connection.kind == Connection::Kind::Cable ? Tr("Local Area Connection") : connection.kind == Connection::Kind::Wireless ? Tr("Wireless Network Connection") : connection.kind == Connection::Kind::Private ? Tr("Virtual Private Connection") : adapter.name();
        int const count = ++counts[title];
        connection.title = count > 1 ? title + QLatin1Char(' ') + QString::number(count) : title;
        all << connection;
    }
    std::ranges::stable_sort(all, {}, &Connection::kind);
    return all;
}

ConnectionWatcher::ConnectionWatcher(QObject* parent)
    : QObject(parent)
{
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &ConnectionWatcher::Refresh);
}

void ConnectionWatcher::SetIsRunning(bool is)
{
    if (is == m_timer.isActive())
        return;
    is ? m_timer.start() : m_timer.stop();
    if (is)
        Refresh();
}

void ConnectionWatcher::Refresh()
{
    if (std::exchange(m_isLooking, true))
        return;
    QThreadPool::globalInstance()->start([that = QPointer(this)] {
        auto found = Find();
        QMetaObject::invokeMethod(qApp, [that, found = std::move(found)] {
            if (!that)
                return;
            that->m_isLooking = false;
            if (found == that->m_all)
                return;
            that->m_all = found;
            Q_EMIT that->Changed();
        });
    });
}

}
