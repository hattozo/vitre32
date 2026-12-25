// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortableExecutable.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Vitre::Import {

// Takes a visual style of Windows XP (.msstyles) apart, that of the ISO or any
// other: for each of its colors, a directory with the pictures and Style.ini, or
// Style-largefonts.ini and so on for other sizes; and for each of both, a color
// scheme that uses it. Returns the names of these. `id` is the name of its file.
//
// Style.ini has the settings of the style as they are, with names in lower case:
//   [button.pushbutton]
//   imagefile=12-button.png
// The original goes beside these directories, for Wine.
// Transparent pixels are already transparent in the pictures. Throws Error.
std::vector<std::string> ImportVisualStyle(PortableExecutable const&, std::string const& id, std::filesystem::path const& styles, std::filesystem::path const& schemes);

}
