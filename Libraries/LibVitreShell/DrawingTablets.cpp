// SPDX-License-Identifier: BSD-2-Clause
#include "DrawingTablets.h"

#include <QDir>
#include <QFile>

namespace Vitre {

QStringList FindTablets()
{
    // Of evdev, on Linux. A tablet is what knows a pen.
    static constexpr int pen = 0x140; // BTN_TOOL_PEN
    static constexpr int bits = int(sizeof(long) * 8);
    auto const read = [](QString const& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
    };
    QDir const devices(qEnvironmentVariable("VITRE_TEST_SYS", QStringLiteral("/sys")) + QStringLiteral("/class/input"));
    QStringList names;
    for (auto const& device : devices.entryList({ QStringLiteral("event*") }, QDir::Dirs)) {
        auto const base = devices.filePath(device) + QStringLiteral("/device/");
        // Words of hexadecimal numbers, the last one for the lowest bits
        auto const words = read(base + QStringLiteral("capabilities/key")).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words.size() <= pen / bits || !(words[words.size() - 1 - pen / bits].toULongLong(nullptr, 16) >> (pen % bits) & 1))
            continue;
        if (auto const name = read(base + QStringLiteral("name")); !name.isEmpty() && !names.contains(name))
            names << name;
    }
    return names;
}

}
