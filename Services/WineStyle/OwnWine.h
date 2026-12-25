// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>

namespace Vitre::Wine {

// The icons of message boxes and of some toolbars are inside of Wine's own
// libraries, where no setting reaches them. So this makes a directory that looks
// like the installed Wine, in ~/.local/share/Vitre32/OwnWine: links to all of its
// files, and copies of three libraries that have the icons of Windows instead.
// The installed Wine and the prefixes stay as they are.
//
// Its directory "path" comes first in $PATH and has scripts called "wine" and so
// on. They start the installed Wine if that is another one by now.
//
// `originals` has the libraries of Windows from the import. Without them, or
// without a Wine that this works with, the directory goes away. Returns whether
// it is there.
bool UpdateOwnWine(std::filesystem::path const& originals);
std::filesystem::path OwnWineDir();

}
