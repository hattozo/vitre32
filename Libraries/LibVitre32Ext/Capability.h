// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace Vitre32 {

// What an extension may do. Anything it was not granted is refused.
enum class Capability : std::uint32_t {
    ReadWindows = 1 << 0,      // titles, app ids and states
    ControlWindows = 1 << 1,   // activate, minimize, move and close
    ReadWorkspaces = 1 << 2,
    SwitchWorkspaces = 1 << 3,
    TaskbarApplets = 1 << 4,
    ReadSystemMetrics = 1 << 5,
};

class Capabilities {
public:
    constexpr Capabilities() = default;
    constexpr Capabilities(Capability c)
        : m_bits(std::uint32_t(c))
    {
    }

    constexpr bool Has(Capability c) const { return m_bits & std::uint32_t(c); }
    constexpr Capabilities operator|(Capabilities other) const
    {
        Capabilities result;
        result.m_bits = m_bits | other.m_bits;
        return result;
    }
    constexpr bool operator==(Capabilities const&) const = default;

private:
    std::uint32_t m_bits { 0 };
};

constexpr Capabilities operator|(Capability a, Capability b) { return Capabilities(a) | b; }

std::string_view ToString(Capability);
std::optional<Capability> ParseCapability(std::string_view);

}
