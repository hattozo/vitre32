// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortableExecutable.h"

#include <LibVitreCore/ConfigFile.h>

#include <filesystem>

namespace Vitre::Import {

// Whether this is a visual style as those of Windows Vista and 7 are.
bool IsBinaryStyle(PortableExecutable const&);

// Takes such a style apart into the same form as ImportVisualStyle() does: the
// pictures and Style.ini, in `directory`. The differences are:
//   [format] version=2
//   [explorer::treeview] inherits=treeview     classes can be based on others
//   [toolbar(hot)]                             and have states without a part
//   [dwmwindow] diskstream=stream-850.png      one picture with all parts,
//   [dwmwindow.topframe] atlasrect=15, 692, 36, 746      and where each is
// `texts` has the names of the fonts: such a file is for one language, and in a
// directory called like it. Throws Error.
void ImportBinaryStyle(PortableExecutable const&, PortableExecutable const* texts, std::filesystem::path const& directory);

}
