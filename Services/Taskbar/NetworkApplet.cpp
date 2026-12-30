// SPDX-License-Identifier: BSD-2-Clause
#include "NetworkApplet.h"
#include "Balloon.h"
#include "Look.h"
#include "NetworkAgent.h"
#include "TrayFlyouts.h"
#include "WirelessFlyout.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QHelpEvent>
#include <QIcon>
#include <QMenu>
#include <QNetworkInterface>
#include <QPainter>
#include <QSocketNotifier>
#include <QProcess>
#include <QStandardPaths>
#include <QToolTip>

#include <algorithm>
#include <memory>
#include <optional>

#ifdef __linux__
#    include <linux/rtnetlink.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

namespace Vitre {

static QByteArray ReadFile(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}
static bool HasManager() { return !QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty(); }

bool NetworkApplet::IsWanted()
{
    return XdgPaths::ShowsNetwork();
}

NetworkApplet::NetworkApplet(QWidget* parent)
    : QWidget(parent)
{
    setProperty(TrayIconProperty, true);
    connect(&m_timer, &QTimer::timeout, this, &NetworkApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        m_isWanted = IsWanted();
        Update();
    });
    m_isWanted = IsWanted();
    connect(&NetworkAgent::Instance(), &NetworkAgent::Needed, this, &NetworkApplet::TellOfKey);
    // At the start, the computer may still be connecting by cable.
    m_tellSoon.setSingleShot(true);
    m_tellSoon.setInterval(4000);
    connect(&m_tellSoon, &QTimer::timeout, this, [this] {
        if (!m_isWanted || Read().isConnected)
            return;
        auto* watcher = new QDBusPendingCallWatcher(ShowBalloon(*this, QStringLiteral("network-wireless"), tr("Wireless Network Connection (%1)").arg(m_needed), tr("Additional information is needed to connect %1.").arg(m_needed) + QLatin1Char('\n') + tr("Click to enter the key"), true), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            watcher->deleteLater();
            if (QDBusPendingReply<uint> const reply = *watcher; reply.isValid())
                m_balloon = reply.value();
        });
    });
    QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this, SLOT(OnBalloonClicked(uint, QString)));
#ifdef __linux__
    // The kernel tells of adapters, addresses and ways, so there is no need to look often.
    if (int const socket = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE); socket >= 0) {
        sockaddr_nl address {};
        address.nl_family = AF_NETLINK;
        address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_IFADDR;
        if (::bind(socket, reinterpret_cast<sockaddr const*>(&address), sizeof address) == 0) {
            auto* notifier = new QSocketNotifier(socket, QSocketNotifier::Read, this);
            connect(notifier, &QSocketNotifier::activated, this, [this, socket] {
                char data[8192];
                while (::recv(socket, data, sizeof data, 0) > 0) {
                }
                if (m_isWanted)
                    m_timer.start(100); // one change brings several
            });
            m_isTold = true;
        } else {
            ::close(socket);
        }
    }
#endif
    m_timer.start(500);
    Update();
}

// Of several in range, only the first one
void NetworkApplet::TellOfKey(QString const& network)
{
    if (m_tellSoon.isActive())
        return;
    m_needed = network;
    m_tellSoon.start();
}

void NetworkApplet::OnBalloonClicked(uint id, QString const&)
{
    if (id == 0 || id != m_balloon)
        return;
    m_balloon = 0;
    if (XdgPaths::IsSince("7"))
        WirelessFlyout::AskToConnect({ m_needed, 0, true, false }, true);
    else
        Q_EMIT ViewNetworks();
}

// The adapter that leads to the rest of the world, or else any that could
NetworkApplet::State NetworkApplet::Read()
{
    QString main;
    for (auto const& line : ReadFile(QStringLiteral("/proc/net/route")).split('\n')) {
        auto const parts = line.simplified().split(' ');
        if (parts.size() > 2 && parts[1] == "00000000" && main.isEmpty())
            main = QString::fromLatin1(parts[0]);
    }
    State best;
    int bestRank = -1;
    for (auto const& adapter : QNetworkInterface::allInterfaces()) {
        bool const isWireless = adapter.type() == QNetworkInterface::Wifi;
        auto const directory = QStringLiteral("/sys/class/net/") + adapter.name();
        // Those of virtual machines and the like have no hardware.
        bool const isReal = QFile::exists(directory + QStringLiteral("/device")) || !QFile::exists(QStringLiteral("/sys/class/net"));
        if (adapter.flags() & QNetworkInterface::IsLoopBack || (!isReal && adapter.name() != main) || (!isWireless && adapter.type() != QNetworkInterface::Ethernet && adapter.name() != main))
            continue;
        bool const isConnected = adapter.flags() & QNetworkInterface::IsUp && adapter.flags() & QNetworkInterface::IsRunning && !adapter.addressEntries().isEmpty();
        int const rank = 4 * (adapter.name() == main) + 2 * isConnected + !isWireless;
        if (rank <= bestRank)
            continue;
        bestRank = rank;
        best = { adapter.name(), isWireless, isConnected, std::max(0, ReadFile(directory + QStringLiteral("/speed")).toInt()), -1, ReadFile(directory + QStringLiteral("/statistics/tx_bytes")).toLongLong(), ReadFile(directory + QStringLiteral("/statistics/rx_bytes")).toLongLong() };
    }
    // For pictures and tests: "off", or the name of the network that it pretends
    if (auto const pretended = qEnvironmentVariable("VITRE_TEST_WIRELESS"); !pretended.isEmpty())
        return { QStringLiteral("wlan0"), true, pretended != QLatin1String("off"), 0, pretended != QLatin1String("off") ? 70 : -1, 0, 0, pretended != QLatin1String("off") };
    best.leadsOut = !main.isEmpty() && best.adapter == main;
    if (best.isWireless) {
        // "wlan0: 0000   60.  -50.  -256"
        for (auto const& line : ReadFile(QStringLiteral("/proc/net/wireless")).split('\n')) {
            auto const parts = line.simplified().split(' ');
            if (parts.size() > 2 && parts[0] == best.adapter.toLatin1() + ':')
                best.signal = std::clamp(int(parts[2].toDouble() * 100 / 70), 0, 100);
        }
    }
    return best;
}

QString NetworkApplet::NameOf(State const& state) const
{
    if (!state.isWireless)
        return tr("Local Area Connection");
    return m_network.isEmpty() ? tr("Wireless Network Connection") : tr("Wireless Network Connection (%1)").arg(m_network);
}

QString NetworkApplet::Speed() const
{
    if (m_state.speed <= 0)
        return {};
    return tr("Speed: %1").arg(m_state.speed >= 1000 ? tr("%1 Gbps").arg(m_state.speed / 1000.0, 0, 'f', 1) : tr("%1 Mbps").arg(double(m_state.speed), 0, 'f', 1));
}

void NetworkApplet::Update()
{
    bool const isWanted = m_isWanted;
    FitTrayCell(*this);
    // Before 7, the monitors light up with each transfer. Else only the strength of a wireless
    // network is left to look at.
    m_timer.setInterval(!isWanted ? 60000 : !XdgPaths::IsSince("7") ? 500 : !m_isTold ? 3000 : m_state.isWireless ? 5000 : 30000);
    auto const now = isWanted ? Read() : State {};
    bool const isSame = now.adapter == m_state.adapter;
    bool const sending = isSame && now.sent != m_state.sent;
    bool const receiving = isSame && now.received != m_state.received;
    bool const changed = !isSame || now.isConnected != m_state.isConnected;
    auto const before = std::exchange(m_state, now);
    setVisible(!now.adapter.isEmpty());
    if (changed || sending != m_isSending || receiving != m_isReceiving) {
        m_isSending = sending;
        m_isReceiving = receiving;
        update();
    }
    if (isWanted && XdgPaths::IsSince("7") && now.isWireless && !now.isConnected)
        LookForNetworks();
    if (changed && isWanted) {
        m_network.clear();
        auto const tell = [this, wasConnected = before.isConnected, isFirst = std::exchange(m_isFirst, false)] {
            // Not at the start, where nothing has changed
            if (isFirst || m_state.adapter.isEmpty() || m_state.isConnected == wasConnected || XdgPaths::Edition() == "2000")
                return;
            if (m_state.isConnected)
                ShowBalloon(*this, QStringLiteral("network-idle"), tr("%1 is now connected").arg(NameOf(m_state)), Speed());
            else
                ShowBalloon(*this, QStringLiteral("network-offline"), NameOf(m_state), m_state.isWireless ? tr("You are not connected to a wireless network.") : tr("A network cable is unplugged."));
        };
        if (now.isWireless && now.isConnected && HasManager()) {
            auto* program = new QProcess(this);
            connect(program, &QProcess::finished, this, [this, program, tell] {
                program->deleteLater();
                for (auto const& network : ParseNetworks(QString::fromUtf8(program->readAllStandardOutput()))) {
                    if (network.isCurrent)
                        m_network = network.name;
                }
                tell();
            });
            program->start(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-f"), QStringLiteral("IN-USE,SIGNAL,SECURITY,SSID"), QStringLiteral("device"), QStringLiteral("wifi"), QStringLiteral("list"), QStringLiteral("--rescan"), QStringLiteral("no") });
        } else {
            tell();
        }
    }
}

// Whether there is anything to connect to, which the icon shows. Only what NetworkManager
// has heard by itself
void NetworkApplet::LookForNetworks()
{
    auto const now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lookedAt < 15000 || !HasManager())
        return;
    m_lookedAt = now;
    auto* program = new QProcess(this);
    connect(program, &QProcess::finished, this, [this, program] {
        program->deleteLater();
        if (bool const can = !ParseNetworks(QString::fromUtf8(program->readAllStandardOutput()), true).isEmpty(); can != m_canConnect) {
            m_canConnect = can;
            update();
        }
    });
    program->start(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-f"), QStringLiteral("IN-USE,SIGNAL,SECURITY,SSID"), QStringLiteral("device"), QStringLiteral("wifi"), QStringLiteral("list"), QStringLiteral("--rescan"), QStringLiteral("no") });
}

QSize NetworkApplet::sizeHint() const { return TrayCell(); }

// Those of Windows 7 don't show what is sent and received.
QString NetworkApplet::IconName() const
{
    if (!m_state.isConnected)
        return m_state.isWireless && XdgPaths::IsSince("7") ? m_canConnect ? QStringLiteral("network-wireless-available") : QStringLiteral("network-wireless-offline") : QStringLiteral("network-offline");
    if (XdgPaths::IsSince("Vista") && m_state.isWireless && m_state.signal >= 0) {
        int const signal = m_state.signal;
        return QStringLiteral("network-wireless-signal-") + QLatin1String(signal > 80 ? "excellent" : signal > 60 ? "good" : signal > 40 ? "ok" : signal > 20 ? "weak" : "poor");
    }
    if (XdgPaths::IsSince("7"))
        return m_state.leadsOut ? QStringLiteral("network-idle") : QStringLiteral("network-local-idle");
    return QLatin1String(m_isSending && m_isReceiving ? "network-transmit-receive" : m_isSending ? "network-transmit" : m_isReceiving ? "network-receive" : "network-idle");
}

void NetworkApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QIcon::fromTheme(IconName(), QIcon::fromTheme(QStringLiteral("network-workgroup"))).paint(&painter, PaintTrayCell(painter, *this, IsPressed(*this)));
}

bool NetworkApplet::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip && XdgPaths::IsSince("7")) {
        auto const text = !m_state.isConnected ? m_canConnect ? tr("Not connected - Connections are available") : tr("Not connected - No connections are available")
                                               : (m_network.isEmpty() ? tr("Network") : m_network) + QLatin1Char('\n') + (m_state.leadsOut ? tr("Internet access") : tr("No Internet access"));
        QToolTip::showText(TipPoint(*this, static_cast<QHelpEvent*>(event)->globalPos(), text), text, this);
        return true;
    }
    if (event->type() == QEvent::ToolTip) {
        QStringList lines { NameOf(m_state) };
        if (m_state.isConnected && !Speed().isEmpty())
            lines << Speed();
        if (m_state.isConnected && m_state.signal >= 0)
            lines << tr("Signal Strength: %1").arg(m_state.signal > 80 ? tr("Excellent") : m_state.signal > 60 ? tr("Very Good") : m_state.signal > 40 ? tr("Good") : m_state.signal > 20 ? tr("Low") : tr("Very Low"));
        lines << (m_state.isConnected ? tr("Status: Connected") : m_state.isWireless ? tr("Not Connected") : tr("A network cable is unplugged."));
        QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), lines.join(QLatin1Char('\n')), this);
        return true;
    }
    return QWidget::event(event);
}

void NetworkApplet::OpenStatus() { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("network"), m_state.adapter }); }

static bool HasWireless()
{
    return HasManager() && (qEnvironmentVariableIsSet("VITRE_TEST_WIRELESS") || std::ranges::any_of(QNetworkInterface::allInterfaces(), [](auto const& adapter) { return adapter.type() == QNetworkInterface::Wifi; }));
}

void NetworkApplet::OpenFlyout()
{
    if (!m_flyout) {
        m_flyout = new NetworkFlyout(this);
        connect(m_flyout, &NetworkFlyout::ViewNetworks, this, &NetworkApplet::ViewNetworks);
    }
    NetworkFlyout::Contents contents;
    contents.hasWireless = HasWireless();
    if (m_state.isConnected) {
        contents.title = tr("Currently connected to:");
        contents.name = !m_network.isEmpty() ? m_network : XdgPaths::IsSince("7") ? tr("Network") : NameOf(m_state);
        contents.access = XdgPaths::IsSince("7") ? m_state.leadsOut ? tr("Internet access") : tr("No Internet access") : tr("Access: %1").arg(m_state.leadsOut ? tr("Local and Internet") : tr("Local only"));
        contents.icon = QIcon::fromTheme(XdgPaths::IsSince("7") ? QStringLiteral("network-place-home") : QStringLiteral("network-idle"), QIcon::fromTheme(QStringLiteral("network-workgroup")));
    } else {
        contents.title = XdgPaths::IsSince("7") ? tr("Not connected") : tr("Not Connected");
        contents.name = m_canConnect && XdgPaths::IsSince("7") ? tr("Connections are available") : XdgPaths::IsSince("7") ? tr("No connections are available") : tr("You are currently not connected to any networks.");
        contents.icon = QIcon::fromTheme(IconName(), QIcon::fromTheme(QStringLiteral("network-workgroup")));
    }
    if (XdgPaths::IsSince("7") && contents.hasWireless) {
        if (!m_wireless)
            m_wireless = new WirelessFlyout(this);
        m_wireless->Show({ contents.title, contents.name, contents.access, m_state.isConnected ? contents.icon : QIcon::fromTheme(m_canConnect ? QStringLiteral("network-wireless-available") : QStringLiteral("network-wireless-offline"), contents.icon) }, *this);
        return;
    }
    m_flyout->Show(contents, *this);
}

void NetworkApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && XdgPaths::IsSince("7") && m_flyout && m_flyout->isVisible())
        m_flyout->hide();
    else if (event->button() == Qt::LeftButton && XdgPaths::IsSince("7") && m_wireless && m_wireless->isVisible())
        m_wireless->hide();
    else if (event->button() == Qt::LeftButton && XdgPaths::IsSince("Vista"))
        OpenFlyout();
    else
        QWidget::mousePressEvent(event);
}

void NetworkApplet::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (!XdgPaths::IsSince("Vista") && event->button() == Qt::LeftButton)
        OpenStatus();
}

void NetworkApplet::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (XdgPaths::IsSince("7")) {
        menu->addAction(tr("T&roubleshoot problems"), this, &NetworkApplet::OpenStatus);
        menu->addAction(tr("&Open Network and Sharing Center"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/NetworkCenter") }); });
        menu->popup(BesideTaskbar(*this, event->globalPos(), menu->sizeHint(), true));
        event->accept();
        return;
    }
    if (HasWireless()) {
        menu->addAction(tr("&View Available Wireless Networks"), this, &NetworkApplet::ViewNetworks);
        menu->addSeparator();
    }
    menu->setDefaultAction(menu->addAction(tr("Stat&us"), this, &NetworkApplet::OpenStatus));
    if (HasManager()) {
        // Connects again, which also asks for another address.
        menu->addAction(tr("Re&pair"), this, [adapter = m_state.adapter] { QProcess::startDetached(QStringLiteral("nmcli"), { QStringLiteral("device"), QStringLiteral("connect"), adapter }); });
    }
    menu->addSeparator();
    menu->addAction(tr("&Open Network Connections"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("network") }); });
    menu->popup(BesideTaskbar(*this, event->globalPos(), menu->sizeHint(), true));
    event->accept();
}

QList<WirelessNetwork> NetworkApplet::ParseNetworks(QString const& text, bool withHidden)
{
    QList<WirelessNetwork> networks;
    std::optional<WirelessNetwork> hidden;
    for (auto const& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // Only the name can have colons, which are marked with a backslash.
        auto name = line.section(QLatin1Char(':'), 3);
        name.replace(QLatin1String("\\:"), QLatin1String(":")).replace(QLatin1String("\\\\"), QLatin1String("\\"));
        auto const security = line.section(QLatin1Char(':'), 2, 2);
        if (name.isEmpty()) {
            if (int const signal = line.section(QLatin1Char(':'), 1, 1).toInt(); line.count(QLatin1Char(':')) >= 3 && (!hidden || hidden->signal < signal))
                hidden = WirelessNetwork { {}, signal, !security.isEmpty() && security != QLatin1String("--"), false };
            continue;
        }
        WirelessNetwork const network { name, line.section(QLatin1Char(':'), 1, 1).toInt(), !security.isEmpty() && security != QLatin1String("--"), line.startsWith(QLatin1Char('*')) };
        auto const known = std::find_if(networks.begin(), networks.end(), [&](auto const& other) { return other.name == name; });
        if (known == networks.end()) {
            networks << network;
        } else {
            known->signal = std::max(known->signal, network.signal);
            known->isCurrent |= network.isCurrent;
        }
    }
    std::stable_sort(networks.begin(), networks.end(), [](auto const& a, auto const& b) { return a.isCurrent != b.isCurrent ? a.isCurrent : a.signal > b.signal; });
    if (hidden && withHidden)
        networks << *hidden;
    return networks;
}

}
