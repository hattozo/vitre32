// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

namespace Vitre {

// The fonts of the color scheme, unless the settings file has others:
//
//   [Fonts]
//   Family=Tahoma
//   Size=8                in points
//   TitleFamily=Tahoma    for titlebars, always bold
//   TitleSize=8
//   FixedFamily=Lucida Console
//   FixedSize=9
//   Antialias=false       the default if the fonts came from Windows, up to XP
struct FontSettings {
    ThemeFont system;
    ThemeFont title;
    ThemeFont menu;
    ThemeFont fixed;
    bool antialias { false };
    bool subpixels { false }; // ClearType, which Vista has turned on

    static FontSettings Load(Theme const&);
};

// Makes the fonts that were imported from Windows available to this process.
bool RegisterFonts();

// Points FONTCONFIG_FILE, and so all programs of the session, to a configuration
// that adds these fonts to the system's and draws them as Windows does.
void UseOwnFontConfiguration();

}
