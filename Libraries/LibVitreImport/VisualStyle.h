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
//
// Styles of Windows Vista and 7 work, too: see BinaryStyle.h. They have only one
// color, but give two schemes: with frames of glass, and without.
struct StyleOptions {
    PortableExecutable const* texts { nullptr }; // the .mui file of one for Vista
    // What the schemes of that are called. By default, like the file
    std::string glassName;
    std::string basicName;
    std::string glassColor; // such as #45409efe, with the opacity first
};
std::vector<std::string> ImportVisualStyle(PortableExecutable const&, std::string const& id, std::filesystem::path const& styles, std::filesystem::path const& schemes, StyleOptions const& = {});

}
