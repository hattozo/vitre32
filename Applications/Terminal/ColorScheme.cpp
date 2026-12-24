// SPDX-License-Identifier: BSD-2-Clause
#include "ColorScheme.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

namespace Vitre32 {

ColorScheme ColorScheme::Load()
{
    ColorScheme scheme;
    // What all terminals agree on: a cube of colors, and shades of gray.
    static constexpr int steps[] = { 0, 95, 135, 175, 215, 255 };
    for (int i = 0; i < 216; ++i)
        scheme.palette[std::size_t(16 + i)] = qRgb(steps[i / 36], steps[i / 6 % 6], steps[i % 6]);
    for (int i = 0; i < 24; ++i)
        scheme.palette[std::size_t(232 + i)] = qRgb(8 + 10 * i, 8 + 10 * i, 8 + 10 * i);

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const name = settings.Get("Theme", "ColorScheme").value_or(ThemeWatcher::Instance().Current().ColorScheme());
    auto path = XdgPaths::FindResource("ColorSchemes/" + name + ".ini");
    if (!path)
        path = XdgPaths::FindResource("ColorSchemes/Default.ini");
    auto const file = path ? ConfigFile::Load(*path).value_or(ConfigFile {}) : ConfigFile {};
    auto const color = [&](char const* section, char const* key, QRgb fallback) {
        auto const parsed = Color::Parse(file.Get(section, key).value_or(""));
        return parsed ? qRgb(parsed->r, parsed->g, parsed->b) : fallback;
    };
    static constexpr char const* names[] = { "Black", "Red", "Green", "Yellow", "Blue", "Magenta", "Cyan", "White" };
    static constexpr QRgb fallbacks[] = { 0xff000000, 0xffcc0000, 0xff3e9a06, 0xffc4a000, 0xff3465a4, 0xff75507b, 0xff06989a, 0xffeeeeee,
        0xff555753, 0xffef2929, 0xff8ae234, 0xfffce94f, 0xff729fcf, 0xffad7fa8, 0xff34e2e2, 0xffffffff };
    for (std::size_t i = 0; i < 8; ++i) {
        scheme.palette[i] = color("Normal", names[i], fallbacks[i]);
        scheme.palette[i + 8] = color("Bright", names[i], fallbacks[i + 8]);
    }
    scheme.foreground = color("Primary", "Foreground", 0xffffffff);
    scheme.background = color("Primary", "Background", 0xff000000);
    scheme.boldIsBright = file.GetBool("Options", "ShowBoldTextAsBright").value_or(true);
    return scheme;
}

}
