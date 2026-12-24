// SPDX-License-Identifier: BSD-2-Clause
#pragma once

namespace Vitre32::VT {

// How many columns a printable character takes: 0, 1 or 2. Not the system's
// wcwidth(), which depends on the locale and differs between systems.
int CharacterWidth(char32_t);

}
