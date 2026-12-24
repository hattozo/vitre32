// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <string>

namespace Vitre32 {

// From the settings file:
//
//   [Fonts]
//   Family=Katica
//   Size=10
//   TitleFamily=Katica    for titlebars, always bold
//   TitleSize=10
//   FixedFamily=Csilla
//   FixedSize=10
//   Antialias=false
//
// Katica and Csilla are SerenityOS's bitmap fonts. They are sharp at size 10,
// and multiples of it.
struct FontSettings {
    std::string family { "Katica" };
    int size { 10 }; // in points
    std::string titleFamily; // the same as the others by default
    int titleSize { 10 };
    std::string fixedFamily { "Csilla" };
    int fixedSize { 10 };
    bool antialias { false };

    static FontSettings Load();
};

// Makes the fonts that come with Vitre32 available to this process.
void RegisterFonts();

}
