// SPDX-License-Identifier: BSD-2-Clause
#include "HardwareWatcher.h"

#include <QSocketNotifier>

#include <unistd.h>
#ifdef __linux__
#    include <linux/netlink.h>
#    include <sys/socket.h>
#endif

namespace Vitre {

HardwareWatcher::HardwareWatcher(QObject* parent)
    : QObject(parent)
{
    m_settled.setSingleShot(true);
    m_settled.setInterval(700);
    connect(&m_settled, &QTimer::timeout, this, &HardwareWatcher::Changed);
#ifdef __linux__
    m_socket = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    sockaddr_nl address {};
    address.nl_family = AF_NETLINK;
    address.nl_groups = 1; // the kernel itself
    if (m_socket < 0 || ::bind(m_socket, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0)
        return;
    connect(new QSocketNotifier(m_socket, QSocketNotifier::Read, this), &QSocketNotifier::activated, this, &HardwareWatcher::Read);
#endif
}

HardwareWatcher::~HardwareWatcher()
{
    if (m_socket >= 0)
        ::close(m_socket);
}

HardwareWatcher::Event HardwareWatcher::Parse(QByteArray const& message)
{
    Event event;
    auto const lines = message.split('\0');
    auto const action = lines.value(0).left(lines.value(0).indexOf('@'));
    if (action != "add" && action != "remove")
        return event;
    QByteArray subsystem, type;
    for (auto const& line : lines) {
        if (line.startsWith("SUBSYSTEM="))
            subsystem = line.mid(10);
        else if (line.startsWith("DEVTYPE="))
            type = line.mid(8);
        else if (line.startsWith("DEVPATH="))
            event.path = QString::fromUtf8(line.mid(8));
    }
    event.isAdded = action == "add";
    event.isUsbDevice = subsystem == "usb" && type == "usb_device";
    // Programs that start and end make others all the time. A virtual input device is that of a
    // driver, such as OpenTabletDriver.
    static QList<QByteArray> const wanted { "usb", "block", "net", "input", "drm", "tty", "sound", "bluetooth", "pci", "power_supply" };
    if (!wanted.contains(subsystem) || (subsystem != "input" && event.path.startsWith(QLatin1String("/devices/virtual/"))))
        event = {};
    return event;
}

void HardwareWatcher::Read()
{
#ifdef __linux__
    for (;;) {
        QByteArray buffer(8192, Qt::Uninitialized);
        sockaddr_nl from {};
        socklen_t size = sizeof from;
        auto const count = ::recvfrom(m_socket, buffer.data(), std::size_t(buffer.size()), 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (count <= 0)
            return;
        if (from.nl_pid != 0)
            continue; // another program pretends
        buffer.truncate(count);
        auto const event = Parse(buffer);
        if (event.path.isEmpty())
            continue;
        m_settled.start();
        if (event.isUsbDevice && event.isAdded)
            Q_EMIT Plugged(event.path);
        else if (event.isUsbDevice)
            Q_EMIT Unplugged(event.path);
    }
#endif
}

}
