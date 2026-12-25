// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <filesystem>

namespace Vitre::Import {

// One size of a font from a .fon file, which old versions of Windows have.
struct BitmapFont {
    struct Glyph {
        std::uint8_t character { 0 }; // in code page 1252, or 437 for the console
        int width { 0 };
        std::vector<bool> pixels; // row by row
    };
    int points { 0 };
    int height { 0 };
    int ascent { 0 };
    int leading { 0 }; // the part of the height above the letters
    bool isForConsole { false }; // the character set that Windows calls OEM
    std::vector<Glyph> glyphs;
};

// All sizes. Throws Error.
std::vector<BitmapFont> ReadFon(Bytes);

// As Windows makes a bold font out of one that has none: everything is drawn
// twice, one pixel apart. The console needs letters that stay in their cells.
BitmapFont Emboldened(BitmapFont const&);

// Today's programs want outlines, so every pixel becomes a square. At the
// font's own size that gives the same picture.
void WriteTrueType(BitmapFont const&, std::string const& family, bool bold, std::filesystem::path const&);

}
