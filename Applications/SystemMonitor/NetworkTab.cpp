// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitre32Shell/HumanSize.h>

#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QHostAddress>
#include <QLocale>
#include <QNetworkInterface>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtEndian>

#include <pwd.h>

namespace Vitre32 {

static QTreeWidget* MakeList(QStringList const& titles)
{
    auto* list = new QTreeWidget;
    list->setHeaderLabels(titles);
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setIconSize({ 16, 16 });
    return list;
}

NetworkTab::NetworkTab()
    : m_adapters(MakeList({ tr("Name"), tr("State"), tr("IPv4"), tr("IPv6"), tr("Received"), tr("Sent"), tr("MAC") }))
    , m_tcp(MakeList({ tr("Local"), tr("Peer"), tr("State"), tr("User") }))
    , m_udp(MakeList({ tr("Local"), tr("Peer"), tr("State"), tr("User") }))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    auto const add = [&](QString const& title, QTreeWidget* list, int stretch) {
        auto* group = new QGroupBox(title);
        auto* column = new QVBoxLayout(group);
        column->setContentsMargins(6, 6, 6, 6);
        column->addWidget(list);
        layout->addWidget(group, stretch);
        return group;
    };
    add(tr("Adapters"), m_adapters, 2);
    m_tcpGroup = add(tr("TCP Sockets"), m_tcp, 3);
    m_udpGroup = add(tr("UDP Sockets"), m_udp, 2);
    m_adapters->setColumnWidth(0, 90);
    m_adapters->setColumnWidth(1, 60);
    for (auto* list : { m_tcp, m_udp }) {
        list->setColumnWidth(0, 170);
        list->setColumnWidth(1, 170);
        list->setColumnWidth(2, 90);
    }
}

void NetworkTab::Update()
{
    m_adapters->clear();
    QLocale const locale;
    for (auto const& adapter : QNetworkInterface::allInterfaces()) {
        QStringList ipv4;
        QStringList ipv6;
        for (auto const& entry : adapter.addressEntries()) {
            auto address = entry.ip();
            address.setScopeId({});
            (address.protocol() == QAbstractSocket::IPv4Protocol ? ipv4 : ipv6) << address.toString();
        }
        // Linux only
        auto const count = [&](char const* name) -> QString {
            QFile file(QStringLiteral("/sys/class/net/%1/statistics/%2").arg(adapter.name(), QLatin1String(name)));
            return file.open(QIODevice::ReadOnly) ? HumanSize(file.readAll().trimmed().toLongLong()) : QString();
        };
        bool const up = adapter.flags() & QNetworkInterface::IsRunning;
        auto* item = new QTreeWidgetItem(m_adapters, { adapter.humanReadableName(), up ? tr("Up") : tr("Down"), ipv4.join(QLatin1String(", ")), ipv6.join(QLatin1String(", ")),
            count("rx_bytes"), count("tx_bytes"), adapter.hardwareAddress() });
        item->setIcon(0, QIcon::fromTheme(up ? QStringLiteral("network-idle") : QStringLiteral("network-offline")));
    }
    m_tcpGroup->setVisible(QFile::exists(QStringLiteral("/proc/net/tcp")));
    m_udpGroup->setVisible(QFile::exists(QStringLiteral("/proc/net/udp")));
    UpdateSockets(*m_tcp, QStringLiteral("tcp"));
    UpdateSockets(*m_udp, QStringLiteral("udp"));
}

static QString UserName(uint id)
{
    auto const* user = ::getpwuid(id);
    return user ? QString::fromLocal8Bit(user->pw_name) : QString::number(id);
}

// 0100007F:1F90, or four such groups for IPv6. Each is in the computer's order.
static QString ParseAddress(QByteArray const& text)
{
    auto const colon = text.indexOf(':');
    auto const raw = QByteArray::fromHex(text.left(colon));
    int const port = text.mid(colon + 1).toInt(nullptr, 16);
    QHostAddress address;
    if (raw.size() == 4) {
        address = QHostAddress(qFromBigEndian(text.left(colon).toUInt(nullptr, 16)));
    } else if (raw.size() == 16) {
        Q_IPV6ADDR bytes;
        for (int i = 0; i < 16; ++i)
            bytes[i] = quint8(raw[QSysInfo::ByteOrder == QSysInfo::LittleEndian ? (i / 4) * 4 + 3 - i % 4 : i]);
        address = QHostAddress(bytes);
    }
    auto const shown = address.protocol() == QAbstractSocket::IPv6Protocol ? QLatin1Char('[') + address.toString() + QLatin1Char(']') : address.toString();
    return shown + QLatin1Char(':') + (port ? QString::number(port) : QStringLiteral("*"));
}

void NetworkTab::UpdateSockets(QTreeWidget& list, QString const& protocol)
{
    static char const* const states[] = { "", QT_TR_NOOP("Established"), QT_TR_NOOP("Connecting"), QT_TR_NOOP("Accepting"), QT_TR_NOOP("Closing"), QT_TR_NOOP("Closing"),
        QT_TR_NOOP("Closed"), QT_TR_NOOP("Closed"), QT_TR_NOOP("Closing"), QT_TR_NOOP("Closing"), QT_TR_NOOP("Listening"), QT_TR_NOOP("Closing") };
    auto const position = list.topLevelItemCount() ? list.indexOfTopLevelItem(list.itemAt(0, 0)) : 0;
    list.clear();
    QList<QTreeWidgetItem*> items;
    for (auto const* suffix : { "", "6" }) {
        QFile file(QStringLiteral("/proc/net/") + protocol + QLatin1String(suffix));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        auto const lines = file.readAll().split('\n');
        for (auto const& line : lines.mid(1)) {
            auto const fields = line.simplified().split(' ');
            if (fields.size() < 8)
                continue;
            int const state = fields[3].toInt(nullptr, 16);
            // For UDP, 7 only means that it has no fixed peer.
            auto const text = state > 0 && state < int(std::size(states)) && !(protocol == QLatin1String("udp") && state == 7) ? tr(states[state]) : tr("Open");
            items << new QTreeWidgetItem({ ParseAddress(fields[1]), ParseAddress(fields[2]), text, UserName(fields[7].toUInt()) });
        }
    }
    list.addTopLevelItems(items);
    if (auto* item = list.topLevelItem(position))
        list.scrollToItem(item, QAbstractItemView::PositionAtTop);
}

}
