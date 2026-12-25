// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

namespace Vitre::Import {

// A shortcut of Windows, a .lnk file. Paths are those of Windows.
struct Shortcut {
    std::string target; // empty if it leads to something else than a file
    std::string description;
    std::string icon; // a file with icons; empty for that of the target
};

// Throws an Error for anything else.
Shortcut ReadShortcut(Bytes const&);

}
