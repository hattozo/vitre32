// SPDX-License-Identifier: BSD-2-Clause
#include "DrawingTablets.h"

#include <QDir>
#include <QFile>

namespace Vitre {

static QString Read(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

static QDir Devices() { return QDir(qEnvironmentVariable("VITRE_TEST_SYS", QStringLiteral("/sys")) + QStringLiteral("/class/input")); }

QStringList FindTablets()
{
    // Of evdev, on Linux. A tablet is what knows a pen.
    static constexpr int pen = 0x140; // BTN_TOOL_PEN
    static constexpr int bits = int(sizeof(long) * 8);
    auto const devices = Devices();
    QStringList names;
    for (auto const& device : devices.entryList({ QStringLiteral("event*") }, QDir::Dirs)) {
        auto const base = devices.filePath(device) + QStringLiteral("/device/");
        // Words of hexadecimal numbers, the last one for the lowest bits
        auto const words = Read(base + QStringLiteral("capabilities/key")).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words.size() <= pen / bits || !(words[words.size() - 1 - pen / bits].toULongLong(nullptr, 16) >> (pen % bits) & 1))
            continue;
        if (auto const name = Read(base + QStringLiteral("name")); !name.isEmpty() && !names.contains(name))
            names << name;
    }
    return names;
}

bool IsPenOnlyMouse()
{
    auto const devices = Devices();
    bool isMouse = false;
    for (auto const& device : devices.entryList({ QStringLiteral("event*") }, QDir::Dirs)) {
        auto const name = Read(devices.filePath(device) + QStringLiteral("/device/name"));
        if (name.startsWith(QLatin1String("OpenTabletDriver Virtual Artist")))
            return false;
        isMouse = isMouse || name == QLatin1String("OpenTabletDriver Virtual Tablet") || name == QLatin1String("OpenTabletDriver Virtual Mouse");
    }
    return isMouse;
}

}
