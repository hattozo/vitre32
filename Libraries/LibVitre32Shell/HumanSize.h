// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

namespace Vitre32 {

// As SerenityOS writes sizes: 176 B, 9.6 KiB
inline QString HumanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    double size = double(bytes);
    int unit = -1;
    do {
        size /= 1024;
        ++unit;
    } while (size >= 1024 && unit < 5);
    return QStringLiteral("%1 %2iB").arg(size, 0, 'f', 1).arg(QLatin1Char("KMGTPE"[unit]));
}

}
