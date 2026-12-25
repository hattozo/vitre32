// SPDX-License-Identifier: BSD-2-Clause
#include "NetworkApplet.h"
#include "Balloon.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QFile>
#include <QHelpEvent>
#include <QIcon>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QToolTip>

#include <algorithm>
#include <memory>

namespace Vitre {

static QByteArray ReadFile(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}
static bool HasManager() { return !QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty(); }

bool NetworkApplet::IsWanted()
{
    return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "ShowNetwork").value_or(XdgPaths::Edition() != "2000");
}

NetworkApplet::NetworkApplet(QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(16);
    connect(&m_timer, &QTimer::timeout, this, &NetworkApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &NetworkApplet::Update);
    m_timer.start(500);
    Update();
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
    bool const isWanted = IsWanted();
    m_timer.setInterval(isWanted ? 500 : 5000);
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

void NetworkApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const* name = !m_state.isConnected ? "network-offline"
        : m_isSending && m_isReceiving      ? "network-transmit-receive"
        : m_isSending                       ? "network-transmit"
        : m_isReceiving                     ? "network-receive"
                                            : "network-idle";
    QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QStringLiteral("network-workgroup"))).paint(&painter, 0, (height() - 16) / 2, 16, 16);
}

bool NetworkApplet::event(QEvent* event)
{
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

void NetworkApplet::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        OpenStatus();
}

void NetworkApplet::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    bool const hasWireless = std::ranges::any_of(QNetworkInterface::allInterfaces(), [](auto const& adapter) { return adapter.type() == QNetworkInterface::Wifi; });
    if (hasWireless && HasManager()) {
        menu->addAction(tr("&View Available Wireless Networks"), this, &NetworkApplet::ShowNetworks);
        menu->addSeparator();
    }
    menu->setDefaultAction(menu->addAction(tr("Stat&us"), this, &NetworkApplet::OpenStatus));
    if (HasManager()) {
        // Connects again, which also asks for another address.
        menu->addAction(tr("Re&pair"), this, [adapter = m_state.adapter] { QProcess::startDetached(QStringLiteral("nmcli"), { QStringLiteral("device"), QStringLiteral("connect"), adapter }); });
    }
    menu->addSeparator();
    menu->addAction(tr("&Open Network Connections"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("network") }); });
    menu->popup(event->globalPos() - QPoint(menu->sizeHint().width(), menu->sizeHint().height()));
    event->accept();
}

QList<WirelessNetwork> NetworkApplet::ParseNetworks(QString const& text)
{
    QList<WirelessNetwork> networks;
    for (auto const& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // Only the name can have colons, which are marked with a backslash.
        auto name = line.section(QLatin1Char(':'), 3);
        name.replace(QLatin1String("\\:"), QLatin1String(":")).replace(QLatin1String("\\\\"), QLatin1String("\\"));
        if (name.isEmpty())
            continue; // hidden
        auto const security = line.section(QLatin1Char(':'), 2, 2);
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
    return networks;
}

void NetworkApplet::ShowNetworks()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("Looking for wireless networks..."))->setEnabled(false);
    auto const place = [this, menu] { menu->popup(mapToGlobal(QPoint(0, 0)) - QPoint(menu->sizeHint().width() - width(), menu->sizeHint().height())); };
    place();
    auto* program = new QProcess(menu);
    connect(program, &QProcess::finished, menu, [this, menu, program, place] {
        auto const networks = ParseNetworks(QString::fromUtf8(program->readAllStandardOutput()));
        menu->clear();
        if (networks.isEmpty())
            menu->addAction(tr("No wireless networks were found in range."))->setEnabled(false);
        for (auto const& network : networks.first(std::min<qsizetype>(networks.size(), 20))) {
            auto text = tr("%1  (%2%)").arg(QString(network.name).replace(QLatin1Char('&'), QLatin1String("&&"))).arg(network.signal);
            auto* action = menu->addAction(network.isSecured ? QIcon::fromTheme(QStringLiteral("dialog-password")) : QIcon(), text, this, [this, network] { Join(network); });
            if (network.isCurrent) {
                action->setIcon({});
                action->setCheckable(true);
                action->setChecked(true);
            }
        }
        place();
    });
    program->start(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-f"), QStringLiteral("IN-USE,SIGNAL,SECURITY,SSID"), QStringLiteral("device"), QStringLiteral("wifi"), QStringLiteral("list") });
}

void NetworkApplet::Join(WirelessNetwork const& network)
{
    if (network.isCurrent)
        return;
    // One that was used before knows its password.
    auto* program = new QProcess(this);
    program->setProcessChannelMode(QProcess::MergedChannels);
    connect(program, &QProcess::finished, this, [this, program, network](int code) {
        program->deleteLater();
        if (code == 0)
            return;
        auto const why = QString::fromUtf8(program->readAll()).trimmed().section(QLatin1Char('\n'), -1);
        if (!network.isSecured) {
            QMessageBox::warning(nullptr, tr("Wireless Network Connection"), tr("Windows is unable to connect to %1.\n\n%2").arg(network.name, why));
            return;
        }
        bool ok = false;
        auto const key = QInputDialog::getText(nullptr, tr("Wireless Network Connection"), tr("The network '%1' requires a network key.\n\nNetwork key:").arg(network.name), QLineEdit::Password, {}, &ok);
        if (!ok || key.isEmpty())
            return;
        // Through its input, as everybody can see the arguments of a program
        auto* again = new QProcess(this);
        again->setProcessChannelMode(QProcess::MergedChannels);
        connect(again, &QProcess::finished, this, [again, network](int result) {
            again->deleteLater();
            if (result != 0)
                QMessageBox::warning(nullptr, tr("Wireless Network Connection"), tr("%1 could not be connected. The network key may be wrong.").arg(network.name));
        });
        again->start(QStringLiteral("nmcli"), { QStringLiteral("--ask"), QStringLiteral("device"), QStringLiteral("wifi"), QStringLiteral("connect"), network.name });
        again->write(key.toUtf8() + '\n');
        again->closeWriteChannel();
    });
    program->start(QStringLiteral("nmcli"), { QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("id"), network.name });
}

}
