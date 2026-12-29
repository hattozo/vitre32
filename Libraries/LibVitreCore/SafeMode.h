// SPDX-License-Identifier: BSD-2-Clause
#pragma once

namespace Vitre {

// Whether the computer was started with "Safe boot" of System Configuration, or from Windows
// Recovery. SafeModeGenerator then leaves out most services, and the session what starts by itself.
enum class SafeMode { None, Minimal, Network };
SafeMode CurrentSafeMode();

}
