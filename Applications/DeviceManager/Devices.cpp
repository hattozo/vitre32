// SPDX-License-Identifier: BSD-2-Clause
#include "Devices.h"

#include <QCoreApplication>
#include <QProcess>

#include <iterator>

namespace Vitre {

static constexpr struct {
    char const* name;
    char const* icon;
} s_classes[] = {
    { QT_TRANSLATE_NOOP("Devices", "Batteries"), "battery" },
    { QT_TRANSLATE_NOOP("Devices", "Bluetooth Radios"), "device-radio" },
    { QT_TRANSLATE_NOOP("Devices", "Computer"), "device-computer" },
    { QT_TRANSLATE_NOOP("Devices", "Disk drives"), "device-disk" },
    { QT_TRANSLATE_NOOP("Devices", "Display adapters"), "device-monitor" },
    { QT_TRANSLATE_NOOP("Devices", "DVD/CD-ROM drives"), "device-optical" },
    { QT_TRANSLATE_NOOP("Devices", "Human Interface Devices"), "device-interface" },
    { QT_TRANSLATE_NOOP("Devices", "IDE ATA/ATAPI controllers"), "device-ide" },
    { QT_TRANSLATE_NOOP("Devices", "IEEE 1394 Bus host controllers"), "device-scsi" },
    { QT_TRANSLATE_NOOP("Devices", "Imaging devices"), "device-imaging" },
    { QT_TRANSLATE_NOOP("Devices", "Keyboards"), "device-keyboard" },
    { QT_TRANSLATE_NOOP("Devices", "Mice and other pointing devices"), "device-mouse" },
    { QT_TRANSLATE_NOOP("Devices", "Modems"), "device-modem" },
    { QT_TRANSLATE_NOOP("Devices", "Monitors"), "device-monitor" },
    { QT_TRANSLATE_NOOP("Devices", "Network adapters"), "device-network" },
    { QT_TRANSLATE_NOOP("Devices", "Other devices"), "device-unknown" },
    { QT_TRANSLATE_NOOP("Devices", "Ports (COM & LPT)"), "device-port" },
    { QT_TRANSLATE_NOOP("Devices", "Printers"), "device-printer" },
    { QT_TRANSLATE_NOOP("Devices", "Processors"), "device-processor" },
    { QT_TRANSLATE_NOOP("Devices", "SCSI and RAID controllers"), "device-scsi" },
    { QT_TRANSLATE_NOOP("Devices", "Sound, video and game controllers"), "device-sound" },
    { QT_TRANSLATE_NOOP("Devices", "System devices"), "device-computer" },
    { QT_TRANSLATE_NOOP("Devices", "Universal Serial Bus controllers"), "device-usb" },
};
static_assert(std::size(s_classes) == std::size_t(DeviceClass::Count));

QString NameOf(DeviceClass kind) { return QCoreApplication::translate("Devices", s_classes[int(kind)].name); }
char const* IconOf(DeviceClass kind) { return s_classes[int(kind)].icon; }

int ParentOf(QList<Device> const& devices, int device)
{
    int best = -1;
    auto const& path = devices[device].path;
    for (int i = 0; i < devices.size(); ++i) {
        auto const& other = devices[i].path;
        if (i != device && path.startsWith(other + QLatin1Char('/')) && (best < 0 || other.size() > devices[best].path.size()))
            best = i;
    }
    return best;
}

QStringList CommandToEnable(Device const& device, bool enable)
{
    if (device.bus == Device::Bus::Usb)
        return { QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("echo \"$2\" > \"$1/authorized\""), QStringLiteral("sh"), device.path, enable ? QStringLiteral("1") : QStringLiteral("0") };
    // A driver of this name doesn't exist, so none takes it.
    if (enable)
        return { QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("echo > \"$1/driver_override\" && echo \"${1##*/}\" > /sys/bus/pci/drivers_probe"), QStringLiteral("sh"), device.path };
    return { QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("echo vitre32-disabled > \"$1/driver_override\" && if [ -e \"$1/driver\" ]; then echo \"${1##*/}\" > \"$1/driver/unbind\"; fi"), QStringLiteral("sh"), device.path };
}

DriverDetails ReadDriver(Device const& device)
{
    DriverDetails details;
    if (device.module.isEmpty())
        return details;
    QProcess program;
    program.start(QStringLiteral("modinfo"), { QStringLiteral("-0"), device.module });
    if (!program.waitForFinished(3000)) {
        program.kill();
        program.waitForFinished(500);
        return details;
    }
    for (auto const& line : program.readAllStandardOutput().split('\0')) {
        auto const text = QString::fromUtf8(line);
        // "filename:  /lib/...", but "license=GPL"
        auto const end = text.startsWith(QLatin1String("filename:")) ? text.indexOf(QLatin1Char(':')) : text.indexOf(QLatin1Char('='));
        auto const key = text.left(end);
        auto const value = text.mid(end + 1).trimmed();
        for (auto const& [name, field] : { std::pair { "filename", &DriverDetails::file }, { "version", &DriverDetails::version }, { "author", &DriverDetails::author },
                 { "description", &DriverDetails::description }, { "license", &DriverDetails::license } }) {
            if (key == QLatin1String(name) && (details.*field).isEmpty())
                details.*field = value;
        }
    }
    return details;
}

}
