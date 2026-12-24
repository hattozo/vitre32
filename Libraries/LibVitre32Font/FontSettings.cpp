// SPDX-License-Identifier: BSD-2-Clause
#include "FontSettings.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>

#include <algorithm>
#include <fontconfig/fontconfig.h>

namespace Vitre32 {

FontSettings FontSettings::Load()
{
    FontSettings fonts;
    fonts.titleFamily = fonts.family;
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile());
    if (!file)
        return fonts;
    fonts.family = file->Get("Fonts", "Family").value_or(fonts.family);
    fonts.size = std::clamp(file->GetInt("Fonts", "Size").value_or(fonts.size), 4, 72);
    fonts.titleFamily = file->Get("Fonts", "TitleFamily").value_or(fonts.family);
    fonts.titleSize = std::clamp(file->GetInt("Fonts", "TitleSize").value_or(fonts.size), 4, 72);
    fonts.fixedFamily = file->Get("Fonts", "FixedFamily").value_or(fonts.fixedFamily);
    fonts.fixedSize = std::clamp(file->GetInt("Fonts", "FixedSize").value_or(fonts.fixedSize), 4, 72);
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
