// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SetupInf.h"

namespace Vitre::Import {

// The values in a part of the registry, from a file such as NTUSER.DAT: those of
// `key` and all keys below it. The names of the keys begin with it. Since Vista,
// this is what the ISO has instead of HIVEDEF.INF. Throws Error.
SetupInf ReadHive(Bytes, std::string_view key);

}
