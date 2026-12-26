// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Vitre::Import {

// A visual style of Windows Vista or 7, as ImportBinaryStyle() has taken it apart, put
// together again as a file in the format of Windows XP, which is the only one that Wine
// reads. It has what programs draw their controls with, but nothing of the shell and
// the DWM. Throws Error.
std::vector<std::uint8_t> MakeOldStyle(std::filesystem::path const& directory);

}
