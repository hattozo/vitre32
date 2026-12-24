// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneVT/Terminal.h>

#include <QRgb>

#include <array>

namespace Serene {

// The colors of a terminal, from SerenityOS's files in ColorSchemes/.
struct ColorScheme {
    std::array<QRgb, 256> palette;
    QRgb foreground;
    QRgb background;
    bool boldIsBright { true };

    // The one that the user or the theme chose.
    static ColorScheme Load();
};

}
