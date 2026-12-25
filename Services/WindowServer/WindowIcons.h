// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreTheme/Canvas.h>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace Vitre {

// The icons of programs, for titlebars and Alt+Tab. Only PNG files are read.
class WindowIcons {
public:
    static constexpr int Size = 16;
    using Pixels = std::array<std::uint32_t, Size * Size>; // premultiplied

    // Null if the program has none. Stays valid for as long as this object.
    Pixels const* For(std::string const& appId);

    // One of the icon theme's, or null.
    Pixels const* Named(std::string const& name);

    static constexpr int LargeSize = 32;
    // The same in a larger size, or that of any program if there is none.
    std::vector<std::uint32_t> const& Large(std::string const& appId);
    std::vector<std::uint32_t> const& LargeNamed(std::string const& name); // of the icon theme

private:
    std::map<std::string, std::optional<Pixels>> m_icons;
    std::map<std::string, std::optional<Pixels>> m_named;
    std::map<std::string, std::vector<std::uint32_t>> m_large;
    std::map<std::string, std::vector<std::uint32_t>> m_largeNamed;
};

// Draws such an icon into premultiplied pixels.
void BlendIcon(std::uint32_t* pixels, int width, int height, Rect const& at, std::span<std::uint32_t const> icon);

}
