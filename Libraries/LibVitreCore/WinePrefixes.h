// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <vector>

namespace Vitre {

// The directories that Wine keeps its Windows in: $WINEPREFIX or ~/.wine, and
// those in [Wine] Prefixes of the settings. Only those that exist.
std::vector<std::filesystem::path> WinePrefixes();

}
