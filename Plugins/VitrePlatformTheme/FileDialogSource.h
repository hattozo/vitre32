// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtParts/PlatformSource.h>

namespace Vitre {

std::unique_ptr<FileDialogSource> MakeOwnFileDialog(FileDialogRequest const&);

}
