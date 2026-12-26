// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

namespace Vitre::Import {

// Windows takes the widths of letters from a table in the font ("hdmx") that has
// them for each size in whole pixels. FreeType ignores it as long as letters are
// smoothed as with ClearType, and rounds the usual widths instead, which are one
// pixel off for a few letters. This changes those a little, so that rounding gives
// the widths of Windows, with the letters in the middle: at 12 pixels, which is the
// size of nearly everything, and at others as far as that goes with it.
//
// Returns the font as it was if it has no such table. Throws Error.
std::vector<std::uint8_t> WithDeviceWidths(Bytes font);

}
