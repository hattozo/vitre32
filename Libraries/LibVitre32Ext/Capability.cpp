// SPDX-License-Identifier: BSD-2-Clause
#include "Capability.h"

namespace Vitre32 {

static constexpr struct {
    Capability capability;
    std::string_view name;
} s_names[] = {
    { Capability::ReadWindows, "ReadWindows" },
    { Capability::ControlWindows, "ControlWindows" },
    { Capability::ReadWorkspaces, "ReadWorkspaces" },
    { Capability::SwitchWorkspaces, "SwitchWorkspaces" },
    { Capability::TaskbarApplets, "TaskbarApplets" },
    { Capability::ReadSystemMetrics, "ReadSystemMetrics" },
};

std::string_view ToString(Capability capability)
{
    for (auto const& entry : s_names) {
        if (entry.capability == capability)
            return entry.name;
    }
    return "Unknown";
}

std::optional<Capability> ParseCapability(std::string_view name)
{
    for (auto const& entry : s_names) {
        if (entry.name == name)
            return entry.capability;
    }
    return {};
}

}
