// SPDX-License-Identifier: BSD-2-Clause
#include "FontSettings.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cmath>
#include <fontconfig/fontconfig.h>

namespace Vitre {

FontSettings FontSettings::Load(Theme const& theme)
{
    FontSettings fonts;
    fonts.system = theme[FontRole::Message];
    fonts.title = theme[FontRole::Caption];
    fonts.menu = theme[FontRole::Menu];
    fonts.fixed = { "Lucida Console", 12, false, false };
    // Other fonts look bad without it.
    fonts.antialias = !XdgPaths::FindResource("Fonts/tahoma.ttf");
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile());
    if (!file)
        return fonts;
    auto const apply = [&](ThemeFont& font, char const* family, char const* size) {
        font.family = file->Get("Fonts", family).value_or(font.family);
        if (auto const points = file->GetInt("Fonts", size))
            font.pixels = int(std::lround(std::clamp(*points, 4, 72) * 96 / 72.0));
    };
    apply(fonts.system, "Family", "Size");
    apply(fonts.menu, "Family", "Size");
    apply(fonts.title, "Family", "Size");
    apply(fonts.title, "TitleFamily", "TitleSize");
    apply(fonts.fixed, "FixedFamily", "FixedSize");
    fonts.antialias = file->GetBool("Fonts", "Antialias").value_or(fonts.antialias);
    return fonts;
}

void RegisterFonts()
{
    static bool const once = [] {
        if (auto const directory = XdgPaths::FindResource("Fonts"))
            FcConfigAppFontAddDir(nullptr, reinterpret_cast<FcChar8 const*>(directory->c_str()));
        return true;
    }();
    (void)once;
}

}
