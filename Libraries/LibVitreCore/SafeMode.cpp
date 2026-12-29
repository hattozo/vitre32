// SPDX-License-Identifier: BSD-2-Clause
#include "SafeMode.h"

#include <cstdlib>
#include <fstream>
#include <string>

namespace Vitre {

SafeMode CurrentSafeMode()
{
    static SafeMode const s_mode = [] {
        std::string kind;
        if (auto const* pretended = std::getenv("VITRE_TEST_SAFE_MODE")) {
            kind = pretended;
        } else {
            std::ifstream options("/proc/cmdline");
            for (std::string option; options >> option;) {
                if (option.starts_with("vitre32.safe="))
                    kind = option.substr(13);
            }
        }
        return kind == "minimal" ? SafeMode::Minimal : kind == "network" ? SafeMode::Network : SafeMode::None;
    }();
    return s_mode;
}

}
