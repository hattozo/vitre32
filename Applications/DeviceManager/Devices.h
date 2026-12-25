// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace Vitre {

// In the order of their names, which are those of Windows
enum class DeviceClass {
    Batteries,
    Bluetooth,
    Computer,
    Disks,
    Displays,
    Optical,
    HumanInterface,
    Ide,
    Firewire,
    Imaging,
    Keyboards,
    Mice,
    Modems,
    Monitors,
    Network,
    Other,
    Ports,
    Printers,
    Processors,
    Scsi,
    Sound,
    System,
    Usb,
    Count,
};
QString NameOf(DeviceClass);
char const* IconOf(DeviceClass);

struct DeviceResource {
    enum Kind { Io, Irq, Memory } kind;
    QString range;
};

struct Device {
    QString path; // in the system's own tree, and unique
    QString name;
    QString maker;
    QString location;
    QString hardwareId;
    QString driver; // as the system calls it, and empty without one
    QString module; // the file of it, if it isn't part of the kernel
    DeviceClass kind { DeviceClass::System };
    QList<DeviceResource> resources;
    enum class Bus { None, Pci, Usb } bus { Bus::None };
    bool needsDriver { false }; // and can't work without
    bool isDisabled { false };
    bool canDisable { false };
    bool isHidden { false }; // only shown when asked for

    bool HasProblem() const { return !isDisabled && needsDriver && driver.isEmpty(); }
    bool operator==(Device const&) const = default;
};
inline bool operator==(DeviceResource const& a, DeviceResource const& b) { return a.kind == b.kind && a.range == b.range; }

// Everything that this computer has. `root` is "" but for tests.
QList<Device> ReadDevices(QString const& root = {});
// The one that it is plugged into, as an index, or -1
int ParentOf(QList<Device> const&, int device);

// What turns a device off and on, as root. It lasts until the computer starts
// again. The arguments follow `sh -c`, and nothing in them is a script but the
// first one.
QStringList CommandToEnable(Device const&, bool enable);

// About a driver: its file, version, author and so on. Asks another program.
struct DriverDetails {
    QString file;
    QString version;
    QString author;
    QString description;
    QString license;
};
DriverDetails ReadDriver(Device const&);

}
