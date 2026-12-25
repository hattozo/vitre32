// SPDX-License-Identifier: BSD-2-Clause
// From /sys, with the names of the hwdata package
#include "Devices.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace Vitre {

static QString Translate(char const* text) { return QCoreApplication::translate("Devices", text); }

static QByteArray ReadBytes(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(1024 * 1024) : QByteArray();
}
static QString Read(QString const& path) { return QString::fromUtf8(ReadBytes(path)).simplified(); }
static QString Real(QString const& path) { return QFileInfo(path).canonicalFilePath(); }
static uint Hex(QString const& text) { return text.toUInt(nullptr, 16); }

namespace {

// "8086  Intel Corporation", then "\t1234  Its device"
class Names {
public:
    Names(QString const& root, char const* file)
    {
        for (auto const* directory : { "/usr/share/hwdata/", "/usr/share/misc/", "/usr/share/", "/var/lib/usbutils/" }) {
            QFile in(root + QLatin1String(directory) + QLatin1String(file));
            if (!in.open(QIODevice::ReadOnly))
                continue;
            uint vendor = 0;
            for (auto line = in.readLine(); !line.isEmpty(); line = in.readLine()) {
                if (line[0] == '#' || line.startsWith("\t\t") || line.size() < 7)
                    continue;
                if (line[0] == 'C' && line[1] == ' ')
                    break; // the classes follow
                bool const isDevice = line[0] == '\t';
                bool ok = false;
                uint const id = line.mid(isDevice, 4).toUInt(&ok, 16);
                if (!ok)
                    continue;
                auto const name = QString::fromUtf8(line.mid(4 + isDevice)).trimmed();
                if (isDevice) {
                    m_devices.insert(vendor << 16 | id, name);
                } else {
                    vendor = id;
                    m_vendors.insert(id, name);
                }
            }
            return;
        }
    }
    QString Vendor(uint id) const { return m_vendors.value(id); }
    QString Of(uint vendor, uint device) const { return m_devices.value(vendor << 16 | device); }

private:
    QHash<uint, QString> m_vendors;
    QHash<uint, QString> m_devices;
};

class Reader {
public:
    explicit Reader(QString const& root)
        : m_root(root)
        , m_sys(root + QStringLiteral("/sys"))
        , m_pci(root, "pci.ids")
        , m_usb(root, "usb.ids")
    {
    }

    QList<Device> All()
    {
        Computer();
        Processors();
        Pci();
        Usb();
        Disks();
        Inputs();
        Monitors();
        Ports();
        Networks();
        Others();
        return std::move(m_devices);
    }

private:
    static QStringList In(QString const& directory) { return QDir(directory).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name); }

    static void TakeDriver(Device& device, QString const& at)
    {
        if (!QFileInfo::exists(at + QStringLiteral("/driver")))
            return;
        device.driver = QFileInfo(Real(at + QStringLiteral("/driver"))).fileName();
        device.module = QFileInfo(Real(at + QStringLiteral("/driver/module"))).fileName();
    }

    void Computer()
    {
        // Many boards have this instead of a name.
        auto const useful = [](QString const& text) { return !text.isEmpty() && !text.contains(QLatin1String("O.E.M"), Qt::CaseInsensitive) && !text.contains(QLatin1String("System Product"), Qt::CaseInsensitive) && text != QLatin1String("Default string"); };
        auto const dmi = m_sys + QStringLiteral("/class/dmi/id/");
        Device device;
        device.path = QStringLiteral("computer");
        device.kind = DeviceClass::Computer;
        for (auto const& [vendor, product] : { std::pair { "sys_vendor", "product_name" }, { "board_vendor", "board_name" } }) {
            auto const name = Read(dmi + QLatin1String(product));
            if (!device.name.isEmpty() || !useful(name))
                continue;
            auto const maker = Read(dmi + QLatin1String(vendor));
            device.maker = useful(maker) ? maker : QString();
            device.name = device.maker.isEmpty() || name.startsWith(device.maker) ? name : device.maker + QLatin1Char(' ') + name;
        }
        if (device.name.isEmpty())
            device.name = Translate(QT_TRANSLATE_NOOP("Devices", "ACPI Multiprocessor PC"));
        m_devices << device;
    }

    void Processors()
    {
        auto const text = QString::fromUtf8(ReadBytes(m_root + QStringLiteral("/proc/cpuinfo")));
        static QRegularExpression const line(QStringLiteral("^(?:model name|Processor|cpu)\\s*:\\s*(.+)$"), QRegularExpression::MultilineOption);
        int number = 0;
        for (auto match = line.globalMatch(text); match.hasNext();) {
            Device device;
            device.path = m_sys + QStringLiteral("/devices/system/cpu/cpu%1").arg(number++);
            device.name = match.next().captured(1).simplified();
            device.kind = DeviceClass::Processors;
            device.maker = device.name.startsWith(QLatin1String("Intel")) ? QStringLiteral("Intel") : device.name.startsWith(QLatin1String("AMD")) ? QStringLiteral("AMD") : QString();
            m_devices << device;
        }
    }

    static DeviceClass OfPci(uint type)
    {
        switch (type >> 16) {
        case 0x01:
            return type >> 8 == 0x0101 || type >> 8 == 0x0105 || type >> 8 == 0x0106 ? DeviceClass::Ide : DeviceClass::Scsi;
        case 0x02:
            return DeviceClass::Network;
        case 0x03:
            return DeviceClass::Displays;
        case 0x04:
            return DeviceClass::Sound;
        case 0x07:
            return type >> 8 == 0x0703 ? DeviceClass::Modems : type >> 8 == 0x0700 || type >> 8 == 0x0701 ? DeviceClass::Ports : DeviceClass::System;
        case 0x09:
            return DeviceClass::HumanInterface;
        case 0x0c:
            return type >> 8 == 0x0c03 ? DeviceClass::Usb : type >> 8 == 0x0c00 ? DeviceClass::Firewire : DeviceClass::System;
        case 0x0d:
            return type >> 8 == 0x0d11 ? DeviceClass::Bluetooth : DeviceClass::Network;
        default:
            return DeviceClass::System;
        }
    }

    // "NVIDIA Corporation" and the like, as people say it
    static QString Short(QString maker)
    {
        static QRegularExpression const rest(QStringLiteral(",? (Corporation|Corp\\.?|Co\\., Ltd\\.?|Inc\\.?|Electronics.*|Semiconductor.*|Ltd\\.?|Limited)$"));
        if (auto const known = maker.section(QLatin1Char('['), 1).section(QLatin1Char(']'), 0, 0); !known.isEmpty())
            return known;
        return maker.remove(rest).remove(rest);
    }

    void Pci()
    {
        auto const directory = m_sys + QStringLiteral("/bus/pci/devices/");
        for (auto const& id : In(directory)) {
            auto const at = directory + id;
            Device device;
            device.path = Real(at);
            device.bus = Device::Bus::Pci;
            uint const vendor = Hex(Read(at + QStringLiteral("/vendor")));
            uint const number = Hex(Read(at + QStringLiteral("/device")));
            device.kind = OfPci(Hex(Read(at + QStringLiteral("/class"))));
            device.maker = m_pci.Vendor(vendor);
            auto name = m_pci.Of(vendor, number);
            // The name on the box of a graphics card is in brackets.
            if (auto const known = name.section(QLatin1Char('['), 1).section(QLatin1Char(']'), 0, 0); device.kind == DeviceClass::Displays && !known.isEmpty())
                name = known;
            device.name = name.isEmpty() ? Translate(QT_TRANSLATE_NOOP("Devices", "PCI Device")) : (Short(device.maker) + QLatin1Char(' ') + name).trimmed();
            device.hardwareId = QStringLiteral("PCI\\VEN_%1&DEV_%2&SUBSYS_%4%3&REV_%5").arg(vendor, 4, 16, QLatin1Char('0')).arg(number, 4, 16, QLatin1Char('0')).arg(Hex(Read(at + QStringLiteral("/subsystem_vendor"))), 4, 16, QLatin1Char('0')).arg(Hex(Read(at + QStringLiteral("/subsystem_device"))), 4, 16, QLatin1Char('0')).arg(Hex(Read(at + QStringLiteral("/revision"))), 2, 16, QLatin1Char('0')).toUpper();
            // "0000:01:00.0"
            device.location = Translate(QT_TRANSLATE_NOOP("Devices", "PCI bus %1, device %2, function %3")).arg(Hex(id.section(QLatin1Char(':'), 1, 1))).arg(Hex(id.section(QLatin1Char(':'), 2).section(QLatin1Char('.'), 0, 0))).arg(id.section(QLatin1Char('.'), 1));
            TakeDriver(device, at);
            device.isDisabled = Read(at + QStringLiteral("/driver_override")) == QLatin1String("vitre32-disabled");
            bool const isOptional = device.kind == DeviceClass::Network || device.kind == DeviceClass::Sound || device.kind == DeviceClass::Bluetooth || device.kind == DeviceClass::Modems;
            device.needsDriver = isOptional || device.kind == DeviceClass::Displays || device.kind == DeviceClass::Usb;
            // Nothing that the computer needs to go on running, or to be used
            device.canDisable = isOptional;
            Resources(device, at);
            m_devices << device;
        }
    }

    static void Resources(Device& device, QString const& at)
    {
        for (auto const& line : ReadBytes(at + QStringLiteral("/resource")).split('\n')) {
            auto const parts = line.simplified().split(' ');
            if (parts.size() != 3)
                continue;
            auto const start = parts[0].toULongLong(nullptr, 16);
            auto const end = parts[1].toULongLong(nullptr, 16);
            auto const flags = parts[2].toULongLong(nullptr, 16);
            bool const isIo = flags & 0x100;
            if (end == 0 || !(flags & 0x300))
                continue;
            int const digits = isIo ? 4 : end > 0xffffffff ? 16 : 8;
            device.resources << DeviceResource { isIo ? DeviceResource::Io : DeviceResource::Memory, QStringLiteral("%1 - %2").arg(start, digits, 16, QLatin1Char('0')).arg(end, digits, 16, QLatin1Char('0')).toUpper() };
        }
        // Newer devices have several of their own.
        auto const own = In(at + QStringLiteral("/msi_irqs"));
        if (auto const irq = own.isEmpty() ? Read(at + QStringLiteral("/irq")) : own.first(); !irq.isEmpty() && irq != QLatin1String("0"))
            device.resources << DeviceResource { DeviceResource::Irq, irq };
    }

    void Usb()
    {
        auto const directory = m_sys + QStringLiteral("/bus/usb/devices/");
        for (auto const& id : In(directory)) {
            auto const at = directory + id;
            if (id.contains(QLatin1Char(':')) || !QFileInfo::exists(at + QStringLiteral("/idVendor")))
                continue; // a part of one
            uint const vendor = Hex(Read(at + QStringLiteral("/idVendor")));
            uint const number = Hex(Read(at + QStringLiteral("/idProduct")));
            bool const isRoot = id.startsWith(QLatin1String("usb"));
            bool const isHub = Hex(Read(at + QStringLiteral("/bDeviceClass"))) == 9;
            Device device;
            device.path = Real(at);
            device.bus = Device::Bus::Usb;
            device.maker = m_usb.Vendor(vendor);
            if (device.maker.isEmpty())
                device.maker = Read(at + QStringLiteral("/manufacturer"));
            device.name = Read(at + QStringLiteral("/product"));
            if (device.name.isEmpty())
                device.name = m_usb.Of(vendor, number);
            if (device.name.isEmpty())
                device.name = Translate(QT_TRANSLATE_NOOP("Devices", "USB Device"));
            device.hardwareId = QStringLiteral("USB\\VID_%1&PID_%2").arg(vendor, 4, 16, QLatin1Char('0')).arg(number, 4, 16, QLatin1Char('0')).toUpper();
            device.location = Translate(QT_TRANSLATE_NOOP("Devices", "USB port %1")).arg(id);
            TakeDriver(device, at);
            device.isDisabled = Read(at + QStringLiteral("/authorized")) == QLatin1String("0");
            // What it is good for is written on its parts.
            QSet<uint> kinds;
            bool isDriven = false;
            for (auto const& part : In(at)) {
                if (!part.contains(QLatin1Char(':')) || !QFileInfo::exists(at + QLatin1Char('/') + part + QStringLiteral("/bInterfaceClass")))
                    continue;
                kinds << Hex(Read(at + QLatin1Char('/') + part + QStringLiteral("/bInterfaceClass")));
                if (QFileInfo::exists(at + QLatin1Char('/') + part + QStringLiteral("/driver"))) {
                    if (!isDriven)
                        TakeDriver(device, at + QLatin1Char('/') + part);
                    isDriven = true;
                }
            }
            if (isRoot)
                device.name = Translate(QT_TRANSLATE_NOOP("Devices", "USB Root Hub"));
            else if (isHub)
                device.name = Translate(QT_TRANSLATE_NOOP("Devices", "Generic USB Hub"));
            device.kind = isHub ? DeviceClass::Usb
                : kinds.contains(1)                ? DeviceClass::Sound
                : kinds.contains(0x0e)             ? DeviceClass::Imaging
                : kinds.contains(6)                ? DeviceClass::Imaging
                : kinds.contains(0xe0)             ? DeviceClass::Bluetooth
                : kinds.contains(7)                ? DeviceClass::Printers
                : kinds.contains(3)                ? DeviceClass::HumanInterface
                : !kinds.isEmpty() && !isDriven && !kinds.contains(0xff) ? DeviceClass::Other
                                                   : DeviceClass::Usb;
            // Pulling out a disk that is in use loses data.
            device.canDisable = !isHub && !kinds.contains(8);
            m_devices << device;
        }
    }

    void Disks()
    {
        auto const directory = m_sys + QStringLiteral("/block/");
        for (auto const& id : In(directory)) {
            auto const at = directory + id + QStringLiteral("/device");
            if (!QFileInfo::exists(at))
                continue; // not a real one
            Device device;
            device.path = Real(directory + id);
            auto const maker = Read(at + QStringLiteral("/vendor"));
            // "ATA" is no maker, and a number that of a bus.
            device.maker = maker == QLatin1String("ATA") || maker.startsWith(QLatin1String("0x")) ? QString() : maker;
            device.name = Read(at + QStringLiteral("/model"));
            if (device.name.isEmpty())
                device.name = Read(at + QStringLiteral("/name"));
            if (device.name.isEmpty())
                device.name = Translate(QT_TRANSLATE_NOOP("Devices", "Disk drive"));
            if (!device.maker.isEmpty() && !device.name.startsWith(device.maker))
                device.name = device.maker + QLatin1Char(' ') + device.name;
            if (Read(directory + id + QStringLiteral("/removable")) == QLatin1String("1") && !id.startsWith(QLatin1String("sr")))
                device.name += Translate(QT_TRANSLATE_NOOP("Devices", " USB Device"));
            device.kind = id.startsWith(QLatin1String("sr")) ? DeviceClass::Optical : DeviceClass::Disks;
            device.location = QStringLiteral("/dev/") + id;
            TakeDriver(device, at);
            m_devices << device;
        }
    }

    // Whether a list of bits, in words from high to low, has this one
    static bool HasBit(QString const& words, int bit)
    {
        auto const list = words.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        int const word = int(list.size()) - 1 - bit / 64;
        return word >= 0 && word < list.size() && (list[word].toULongLong(nullptr, 16) >> bit % 64 & 1);
    }

    void Inputs()
    {
        auto const directory = m_sys + QStringLiteral("/class/input/");
        for (auto const& id : In(directory)) {
            if (!id.startsWith(QLatin1String("input")))
                continue;
            auto const at = directory + id;
            Device device;
            device.path = Real(at);
            device.name = Read(at + QStringLiteral("/name"));
            auto const keys = Read(at + QStringLiteral("/capabilities/key"));
            auto const relative = Read(at + QStringLiteral("/capabilities/rel"));
            auto const absolute = Read(at + QStringLiteral("/capabilities/abs"));
            constexpr int KeyA = 30, KeyZ = 44, ButtonLeft = 0x110, ButtonTouch = 0x14a, ButtonGamepad = 0x130;
            if (HasBit(keys, ButtonLeft) && (HasBit(relative, 0) || HasBit(absolute, 0)))
                device.kind = DeviceClass::Mice;
            else if (HasBit(keys, KeyA) && HasBit(keys, KeyZ))
                device.kind = DeviceClass::Keyboards;
            else if (HasBit(keys, ButtonTouch) || HasBit(keys, ButtonGamepad))
                device.kind = DeviceClass::HumanInterface;
            else
                device.kind = DeviceClass::System;
            // Such as whether something is plugged into a socket
            device.isHidden = keys.isEmpty() || keys == QLatin1String("0");
            device.isHidden |= device.path.contains(QLatin1String("/devices/virtual/"));
            // A button of a device that is there already
            device.isHidden |= device.kind == DeviceClass::System && !device.path.contains(QLatin1String("LNX"));
            TakeDriver(device, at + QStringLiteral("/device"));
            // A keyboard is often there several times.
            bool const isKnown = std::any_of(m_devices.begin(), m_devices.end(), [&](Device const& other) { return other.kind == device.kind && other.name == device.name; });
            if (!isKnown)
                m_devices << device;
        }
    }

    void Monitors()
    {
        auto const directory = m_sys + QStringLiteral("/class/drm/");
        for (auto const& id : In(directory)) {
            auto const at = directory + id;
            if (!id.contains(QLatin1Char('-')) || Read(at + QStringLiteral("/status")) != QLatin1String("connected"))
                continue;
            Device device;
            device.path = Real(at);
            device.kind = DeviceClass::Monitors;
            device.location = id.section(QLatin1Char('-'), 1);
            auto const edid = ReadBytes(at + QStringLiteral("/edid"));
            if (edid.size() >= 128) {
                // Its name is in one of four blocks, and the maker three letters.
                for (int block = 54; block <= 108; block += 18) {
                    if (edid[block] == 0 && edid[block + 1] == 0 && uchar(edid[block + 3]) == 0xfc)
                        device.name = QString::fromLatin1(edid.mid(block + 5, 13)).section(QLatin1Char('\n'), 0, 0).trimmed();
                }
                uint const letters = uint(uchar(edid[8])) << 8 | uchar(edid[9]);
                QString code;
                for (int shift = 10; shift >= 0; shift -= 5)
                    code += QChar(ushort('A' - 1 + (letters >> shift & 31)));
                device.hardwareId = QStringLiteral("MONITOR\\%1%2").arg(code).arg(uint(uchar(edid[11])) << 8 | uchar(edid[10]), 4, 16, QLatin1Char('0')).toUpper();
                device.maker = MakerOf(code);
            }
            if (device.name.isEmpty())
                device.name = device.maker.isEmpty() ? Translate(QT_TRANSLATE_NOOP("Devices", "Plug and Play Monitor")) : Translate(QT_TRANSLATE_NOOP("Devices", "%1 Monitor")).arg(device.maker);
            m_devices << device;
        }
    }
    QString MakerOf(QString const& code) const
    {
        for (auto const& line : ReadBytes(m_root + QStringLiteral("/usr/share/hwdata/pnp.ids")).split('\n')) {
            if (line.startsWith(code.toLatin1() + '\t'))
                return QString::fromUtf8(line.mid(4)).trimmed();
        }
        return {};
    }

    void Ports()
    {
        auto const directory = m_sys + QStringLiteral("/class/tty/");
        for (auto const& id : In(directory)) {
            bool const isUsb = id.startsWith(QLatin1String("ttyUSB")) || id.startsWith(QLatin1String("ttyACM"));
            // Many are only reserved.
            bool const isBuiltIn = id.startsWith(QLatin1String("ttyS")) && !Read(directory + id + QStringLiteral("/type")).isEmpty() && Read(directory + id + QStringLiteral("/type")) != QLatin1String("0");
            if (!isUsb && !isBuiltIn)
                continue;
            Device device;
            device.path = Real(directory + id);
            device.name = (isUsb ? Translate(QT_TRANSLATE_NOOP("Devices", "USB Serial Port (%1)")) : Translate(QT_TRANSLATE_NOOP("Devices", "Communications Port (%1)"))).arg(id);
            device.location = QStringLiteral("/dev/") + id;
            device.kind = DeviceClass::Ports;
            TakeDriver(device, directory + id + QStringLiteral("/device"));
            m_devices << device;
        }
    }

    void Networks()
    {
        auto const directory = m_sys + QStringLiteral("/class/net/");
        for (auto const& id : In(directory)) {
            auto const at = Real(directory + id);
            bool const isVirtual = at.contains(QLatin1String("/devices/virtual/"));
            bool const isUsb = at.contains(QLatin1String("/usb"));
            if (!isVirtual && !isUsb)
                continue; // it is there as a card already
            Device device;
            device.path = at;
            device.name = id;
            for (auto const& other : std::as_const(m_devices)) {
                if (isUsb && other.bus == Device::Bus::Usb && at.startsWith(other.path + QLatin1Char('/')))
                    device.name = other.name;
            }
            device.kind = DeviceClass::Network;
            device.isHidden = isVirtual;
            TakeDriver(device, directory + id + QStringLiteral("/device"));
            m_devices << device;
        }
    }

    void Others()
    {
        auto const supplies = m_sys + QStringLiteral("/class/power_supply/");
        for (auto const& id : In(supplies)) {
            auto const at = supplies + id;
            auto const type = Read(at + QStringLiteral("/type"));
            // Those of a mouse or headphones are not this computer's.
            if (Read(at + QStringLiteral("/scope")) == QLatin1String("Device") || (type != QLatin1String("Battery") && type != QLatin1String("Mains")))
                continue;
            Device device;
            device.path = Real(at);
            device.kind = DeviceClass::Batteries;
            device.maker = Read(at + QStringLiteral("/manufacturer"));
            device.name = type == QLatin1String("Mains") ? Translate(QT_TRANSLATE_NOOP("Devices", "AC Adapter")) : Translate(QT_TRANSLATE_NOOP("Devices", "ACPI-Compliant Control Method Battery"));
            m_devices << device;
        }
        // The names are those of Windows.
        static constexpr std::pair<char const*, char const*> known[] = {
            { "PNP0000", QT_TRANSLATE_NOOP("Devices", "Programmable interrupt controller") }, { "PNP0100", QT_TRANSLATE_NOOP("Devices", "System timer") }, { "PNP0103", QT_TRANSLATE_NOOP("Devices", "High precision event timer") },
            { "PNP0200", QT_TRANSLATE_NOOP("Devices", "Direct memory access controller") }, { "PNP0303", QT_TRANSLATE_NOOP("Devices", "Standard PS/2 Keyboard port") }, { "PNP0800", QT_TRANSLATE_NOOP("Devices", "System speaker") },
            { "PNP0b00", QT_TRANSLATE_NOOP("Devices", "System CMOS/real time clock") }, { "PNP0c02", QT_TRANSLATE_NOOP("Devices", "Motherboard resources") }, { "PNP0c04", QT_TRANSLATE_NOOP("Devices", "Numeric data processor") }
        };
        auto const pnp = m_sys + QStringLiteral("/bus/pnp/devices/");
        for (auto const& id : In(pnp)) {
            auto const ids = Read(pnp + id + QStringLiteral("/id")).split(QLatin1Char(' '));
            for (auto const& [code, name] : known) {
                if (!ids.contains(QLatin1String(code), Qt::CaseInsensitive))
                    continue;
                Device device;
                device.path = Real(pnp + id);
                device.name = Translate(name);
                device.maker = Translate(QT_TRANSLATE_NOOP("Devices", "(Standard system devices)"));
                device.hardwareId = QStringLiteral("ACPI\\") + QString::fromLatin1(code).toUpper();
                TakeDriver(device, pnp + id);
                m_devices << device;
                break;
            }
        }
        for (auto const& id : In(m_sys + QStringLiteral("/class/tpm"))) {
            Device device;
            device.path = Real(m_sys + QStringLiteral("/class/tpm/") + id);
            device.name = Translate(QT_TRANSLATE_NOOP("Devices", "Trusted Platform Module"));
            TakeDriver(device, device.path + QStringLiteral("/device"));
            m_devices << device;
        }
    }

    QString const m_root;
    QString const m_sys;
    Names const m_pci;
    Names const m_usb;
    QList<Device> m_devices;
};

}

QList<Device> ReadDevices(QString const& root) { return Reader(root).All(); }

}
