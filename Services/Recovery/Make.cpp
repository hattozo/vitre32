// SPDX-License-Identifier: BSD-2-Clause
// Prepares what Recovery needs, in one file, as it runs where there is nothing else:
//   MakeRecovery EDITION IMPORT RESOURCES FILE [SETTINGS]
// IMPORT is the directory of a version of Windows, which may be missing, RESOURCES that of
// our own files (Fonts, Icons), and SETTINGS those of the login screen, for the modes of
// the monitors.
#include "PackedPhrases.h"

#include <Pictures.h>

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>
#include <LibVitreImport/Image.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_LCD_FILTER_H

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>

namespace fs = std::filesystem;
using Vitre::Boot::Picture;
using Vitre::Boot::Pictures;

static std::optional<Picture> Load(fs::path const& path, int size = 0)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    try {
        std::vector<std::uint8_t> const data { std::istreambuf_iterator<char>(file), {} };
        auto const image = Vitre::Import::ReadPng(data);
        if (size && (image.width != size || image.height != size))
            return std::nullopt;
        Picture picture { image.width, image.height, {} };
        for (auto const pixel : image.pixels) {
            auto const part = [&](int shift) { return ((pixel >> shift & 0xff) * (pixel >> 24) + 127) / 255 << shift; };
            picture.pixels.push_back((pixel & 0xff000000) | part(16) | part(8) | part(0));
        }
        return picture;
    } catch (std::exception const& error) {
        std::fprintf(stderr, "MakeRecovery: %s: %s\n", path.c_str(), error.what());
        return std::nullopt;
    }
}

static FT_Library s_library = nullptr;

// Draws letters into cells, `columns` of them in a row. Each point says how much of the three
// colors of a point on the screen is covered.
struct Sheet {
    Picture picture;
    int cell;
    int height;
    int columns;
    int baseline;
    bool isSmooth;

    // How wide it is
    int Add(FT_Face face, char32_t letter, int index, int fixedWidth, bool isBold)
    {
        if (FT_Load_Char(face, letter, (isSmooth ? FT_LOAD_TARGET_LCD : FT_LOAD_TARGET_MONO) | FT_LOAD_RENDER) != 0)
            return 0;
        auto const& glyph = *face->glyph;
        int const own = int(glyph.advance.x + 32) / 64;
        int const shift = fixedWidth ? (fixedWidth - own) / 2 : 0;
        bool const isLcd = glyph.bitmap.pixel_mode == FT_PIXEL_MODE_LCD;
        int const width = int(glyph.bitmap.width) / (isLcd ? 3 : 1);
        for (int row = 0; row < int(glyph.bitmap.rows); ++row) {
            for (int column = 0; column < width; ++column) {
                auto const* line = glyph.bitmap.buffer + row * glyph.bitmap.pitch;
                std::uint32_t value = 0;
                if (isLcd)
                    value = std::uint32_t(line[column * 3]) << 16 | std::uint32_t(line[column * 3 + 1]) << 8 | line[column * 3 + 2];
                else if (glyph.bitmap.pixel_mode == FT_PIXEL_MODE_GRAY)
                    value = line[column] * 0x10101u;
                else if (glyph.bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
                    value = line[column / 8] >> (7 - column % 8) & 1 ? 0xffffff : 0;
                // Fonts of East Asia have no bold letters, so Windows draws them twice.
                for (int by = 0; value && by <= int(isBold); ++by) {
                    int const x = cell / 4 + shift + glyph.bitmap_left + column + by, y = baseline - glyph.bitmap_top + row;
                    if (x >= 0 && x < cell && y >= 0 && y < height)
                        picture.pixels[std::size_t(index / columns * height + y) * std::size_t(picture.width) + std::size_t(index % columns * cell + x)] = value;
                }
            }
        }
        return fixedWidth ? fixedWidth : own + isBold;
    }
};

// The font with this name in a directory. A .ttc has several.
static FT_Face FindFace(fs::path const& directory, std::string const& family)
{
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        FT_Long count = 1;
        for (FT_Long i = 0; i < count; ++i) {
            FT_Face face = nullptr;
            if (FT_New_Face(s_library, it->path().c_str(), i, &face) != 0)
                break;
            count = face->num_faces;
            if (face->family_name && family == face->family_name)
                return face;
            FT_Done_Face(face);
        }
    }
    return nullptr;
}

// Those that the translations need besides ASCII
static void AddMoreLetters(Pictures& result, std::string const& name, std::set<char32_t> const& letters, std::string const& english, int pixels, int fixedWidth, bool isBold)
{
    auto const* first = result.Find(("letters-" + name).c_str());
    auto const* widths = result.Find(("widths-" + name).c_str());
    if (letters.empty() || !first || !widths)
        return;
    auto const wanted = Vitre::FontForLanguage(english, pixels);
    auto const directory = Vitre::LanguageDirectory(Vitre::Language()) / "Fonts";
    auto* face = FindFace(directory, wanted.family);
    if (!face && FT_New_Face(s_library, Vitre::FontFileForLanguage().c_str(), 0, &face) != 0)
        return;
    FT_Set_Pixel_Sizes(face, 0, FT_UInt(wanted.pixels));
    int const cell = first->width / 95, columns = 64, count = int(letters.size());
    Sheet sheet { { cell * columns, (count + columns - 1) / columns * first->height, {} }, cell, first->height, columns, int(widths->At(95, 0)), false };
    sheet.picture.pixels.resize(std::size_t(sheet.picture.width) * std::size_t(sheet.picture.height));
    Picture codes { count, 2, std::vector<std::uint32_t>(std::size_t(count) * 2) };
    int index = 0;
    for (auto const letter : letters) {
        codes.pixels[std::size_t(index)] = letter;
        codes.pixels[std::size_t(count + index)] = std::uint32_t(sheet.Add(face, letter, index, fixedWidth && letter >= 0x2e80 ? 2 * fixedWidth : fixedWidth, isBold));
        ++index;
    }
    FT_Done_Face(face);
    result.pictures["more-" + name] = std::move(sheet.picture);
    result.pictures["codes-" + name] = std::move(codes);
}

// All letters of ASCII beside each other. Each point says how much of the three colors of
// a point on the screen is covered. The last width is the height of the baseline.
static bool AddLetters(Pictures& result, std::string const& name, fs::path const& font, int pixels, int fixedWidth = 0, bool isSmooth = true)
{
    FT_Face face = nullptr;
    if (FT_New_Face(s_library, font.c_str(), 0, &face) != 0)
        return false;
    FT_Library_SetLcdFilter(s_library, FT_LCD_FILTER_DEFAULT);
    FT_Set_Pixel_Sizes(face, 0, FT_UInt(pixels));
    int const cell = (pixels * 2 + 3) / 4 * 4, height = pixels * 3 / 2;
    int const baseline = int(face->size->metrics.ascender + 32) / 64;
    Sheet sheet { { cell * 95, height, std::vector<std::uint32_t>(std::size_t(cell) * 95 * std::size_t(height)) }, cell, height, 95, baseline, isSmooth };
    Picture widths { 96, 1, std::vector<std::uint32_t>(96) };
    widths.pixels[95] = std::uint32_t(baseline);
    for (int i = 0; i < 95; ++i)
        widths.pixels[std::size_t(i)] = std::uint32_t(sheet.Add(face, char32_t(' ' + i), i, fixedWidth, false));
    FT_Done_Face(face);
    result.pictures["letters-" + name] = std::move(sheet.picture);
    result.pictures["widths-" + name] = std::move(widths);
    return true;
}

// The first picture of an Xcursor file with this size, and where its tip is
static bool AddPointer(Pictures& result, std::string const& name, fs::path const& path)
{
    std::ifstream file(path, std::ios::binary);
    auto const read = [&] {
        std::uint8_t bytes[4] {};
        file.read(reinterpret_cast<char*>(bytes), 4);
        return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 | std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
    };
    if (!file || read() != 0x72756358)
        return false;
    read(), read();
    auto const count = std::min(read(), 200u);
    std::uint32_t best = 0, bestSize = 0;
    for (std::uint32_t i = 0; i < count && file; ++i) {
        auto const type = read(), size = read(), place = read();
        if (type == 0xfffd0002 && (!best || (size <= 32 && size > bestSize)))
            best = place, bestSize = size;
    }
    file.clear();
    file.seekg(best);
    read(), read(), read(), read();
    auto const width = read(), height = read(), x = read(), y = read();
    read();
    if (!best || !file || width < 1 || height < 1 || width > 64 || height > 64 || x > 64 || y > 64)
        return false;
    Picture picture { int(width), int(height), {} };
    for (std::uint32_t i = 0; i < width * height; ++i)
        picture.pixels.push_back(read());
    if (!file)
        return false;
    result.pictures[name] = std::move(picture);
    result.pictures[name + "-tip"] = { 2, 1, { x, y } };
    return true;
}

int main(int argc, char** argv)
{
    if (argc != 5 && argc != 6) {
        std::fputs("usage: MakeRecovery EDITION IMPORT RESOURCES FILE [SETTINGS]\n", stderr);
        return 2;
    }
    // SETTINGS are those of the login screen, whose language this has, too.
    if (argc == 6)
        ::setenv("XDG_CONFIG_HOME", fs::path(argv[5]).parent_path().parent_path().c_str(), 1);
    if (FT_Init_FreeType(&s_library) != 0)
        return 1;
    std::string const edition = argv[1];
    fs::path const import = argv[2], own = argv[3], file = argv[4];
    Pictures result;
    result.edition = edition;

    // As in the recovery of Windows; the console has the letters of its boot manager.
    auto const letters = [&](std::string const& name, std::initializer_list<char const*> fonts, int pixels, int fixedWidth = 0, bool isSmooth = true) {
        for (auto const& directory : { import / "Fonts", own / "Fonts" }) {
            for (auto const* font : fonts) {
                std::error_code ec;
                if (fs::exists(directory / font, ec) && AddLetters(result, name, directory / font, pixels, fixedWidth, isSmooth))
                    return;
            }
        }
        std::fprintf(stderr, "MakeRecovery: no letters for \"%s\"\n", name.c_str());
    };
    letters("regular", { "tahoma.ttf" }, 11);
    letters("bold", { "tahomabd.ttf" }, 11);
    letters("headline", { "microssbd.ttf", "tahomabd.ttf" }, 13, 0, false);
    letters("console", { "consola.ttf", "lucon.ttf", "cour.ttf", "tahoma.ttf" }, 20, 12);
    if (!result.Find("letters-regular"))
        return 1;

    if (auto const phrases = Vitre::Phrases::ForLanguage(); !phrases.All().empty()) {
        std::set<char32_t> more;
        for (auto const& [english, translation] : phrases.All()) {
            for (std::size_t at = 0; at < translation.size();) {
                if (auto const letter = Vitre::Recovery::NextLetter(translation, at); letter >= 127)
                    more.insert(letter);
            }
        }
        AddMoreLetters(result, "regular", more, "Tahoma", 11, 0, false);
        AddMoreLetters(result, "bold", more, "Tahoma", 11, 0, true);
        AddMoreLetters(result, "headline", more, "Tahoma", 13, 0, true);
        AddMoreLetters(result, "console", more, "Lucida Console", 20, 12, false);
        result.pictures[Vitre::Recovery::PhrasesName] = Vitre::Recovery::PackPhrases(phrases);
    }

    if (auto background = Load(import / "Bitmaps/Recovery.png"))
        result.pictures["background"] = std::move(*background);
    auto const icon = [&](std::string const& name, std::initializer_list<char const*> names) {
        for (int const size : { 16, 32 }) {
            [&] {
                for (auto const& theme : { import / "Icons" / ("Vitre32-" + edition), own / "Icons/Vitre32" }) {
                    for (auto const* one : names) {
                        if (auto picture = Load(theme / (std::to_string(size) + "x" + std::to_string(size)) / (std::string(one) + ".png"), size)) {
                            result.pictures[name + "-" + std::to_string(size)] = std::move(*picture);
                            return;
                        }
                    }
                }
            }();
        }
    };
    icon("startup-repair", { "vitre32-startup-repair", "drive-harddisk" });
    // The original shows the large one smaller there.
    if (auto const* large = result.Find("startup-repair-32")) {
        Picture small { 16, 16, {} };
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                std::uint32_t mixed = 0;
                for (int shift = 0; shift < 32; shift += 8) {
                    std::uint32_t sum = 2;
                    for (int i = 0; i < 4; ++i)
                        sum += large->At(2 * x + i % 2, 2 * y + i / 2) >> shift & 255;
                    mixed |= sum / 4 << shift;
                }
                small.pixels.push_back(mixed);
            }
        }
        result.pictures["startup-repair-16"] = std::move(small);
    }
    icon("system-restore", { "vitre32-system-restore", "preferences-system-time" });
    icon("system-image", { "vitre32-system-image", "drive-harddisk" });
    icon("memory-diagnostic", { "vitre32-memory-diagnostic", "utilities-system-monitor" });
    icon("command-prompt", { "utilities-terminal" });
    icon("error", { "dialog-error" });
    icon("warning", { "dialog-warning" });
    icon("question", { "dialog-question" });
    icon("information", { "dialog-information" });
    for (auto const& theme : { import / "Icons" / ("Vitre32-" + edition), own / "Icons/Vitre32", fs::path("/usr/share/icons/Adwaita") }) {
        if (result.Find("pointer"))
            break;
        for (auto const* name : { "default", "left_ptr" })
            result.Find("pointer") || AddPointer(result, "pointer", theme / "cursors" / name);
        for (auto const* name : { "pointer", "hand2", "hand1" })
            result.Find("hand") || AddPointer(result, "hand", theme / "cursors" / name);
    }
    if (argc == 6)
        result.ReadModes(argv[5]);

    // Whoever reads it never sees half of it.
    auto const next = fs::path(file.string() + ".new");
    std::error_code ec;
    if (!result.Write(next) || (fs::rename(next, file, ec), ec)) {
        std::fprintf(stderr, "MakeRecovery: %s cannot be written\n", file.c_str());
        fs::remove(next, ec);
        return 1;
    }
    return 0;
}
