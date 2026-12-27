// SPDX-License-Identifier: BSD-2-Clause
// Prepares what BootScreen shows, from the pictures of an import:
//   MakeBootScreen EDITION PICTURES FONTS FILE [SETTINGS]
// PICTURES is the directory "Bitmaps" of the import, FONTS those of its fonts or of our own,
// and SETTINGS those of the login screen, for the modes of the monitors.
#include "Pictures.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreImport/Image.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using Vitre::Boot::Picture;
using Vitre::Boot::Pictures;

static std::optional<Picture> Load(fs::path const& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    std::vector<std::uint8_t> const data { std::istreambuf_iterator<char>(file), {} };
    auto const image = Vitre::Import::ReadPng(data);
    Picture picture { image.width, image.height, {} };
    for (auto const pixel : image.pixels) {
        // The ones without color that some have are black.
        auto const part = [&](int shift) { return ((pixel >> shift & 0xff) * (pixel >> 24) / 255) << shift; };
        picture.pixels.push_back(part(16) | part(8) | part(0));
    }
    return picture;
}

// One part of a picture as large as the screen
static Picture Cut(Picture const& from, int x, int y, int width, int height)
{
    Picture part { width, height, std::vector<std::uint32_t>(std::size_t(width) * std::size_t(height)) };
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            if (x + column < from.width && y + row < from.height)
                part.pixels[std::size_t(row) * std::size_t(width) + std::size_t(column)] = from.At(x + column, y + row);
        }
    }
    return part;
}

// Text on black, as Windows 7 draws it itself: without hinting, and each letter where it
// belongs. The picture ends where the letters do.
static std::optional<Picture> Write(fs::path const& font, double size, std::string_view text, int brightness)
{
    static FT_Library s_library = nullptr;
    FT_Face face = nullptr;
    if ((!s_library && FT_Init_FreeType(&s_library) != 0) || FT_New_Face(s_library, font.c_str(), 0, &face) != 0)
        return std::nullopt;
    FT_Set_Char_Size(face, 0, FT_F26Dot6(size * 64), 72, 72);
    int const line = int(size * 2);
    Picture all { int(size * double(text.size())) + 20, line, {} };
    all.pixels.resize(std::size_t(all.width) * std::size_t(all.height));
    double x = 4;
    int left = all.width, right = 0, top = all.height, bottom = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        unsigned character = std::uint8_t(text[i]);
        // UTF-8, of which a broken end is left out
        if (int const more = character >= 0xf0 ? 3 : character >= 0xe0 ? 2 : character >= 0xc0 ? 1 : 0) {
            character &= 0x3fu >> more;
            for (int j = 0; j < more && i + 1 < text.size(); ++j)
                character = character << 6 | (std::uint8_t(text[++i]) & 0x3fu);
        }
        if (FT_Load_Char(face, character, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0)
            continue;
        auto* glyph = face->glyph;
        FT_Outline_Translate(&glyph->outline, FT_Pos((x - std::floor(x)) * 64), 0);
        FT_Render_Glyph(glyph, FT_RENDER_MODE_NORMAL);
        for (int row = 0; row < int(glyph->bitmap.rows); ++row) {
            for (int column = 0; column < int(glyph->bitmap.width); ++column) {
                int const toX = int(x) + glyph->bitmap_left + column, toY = int(size * 1.4) - glyph->bitmap_top + row;
                unsigned const value = glyph->bitmap.buffer[row * glyph->bitmap.pitch + column] * unsigned(brightness) / 255;
                if (toX < 0 || toX >= all.width || toY < 0 || toY >= all.height || value == 0)
                    continue;
                auto& pixel = all.pixels[std::size_t(toY) * std::size_t(all.width) + std::size_t(toX)];
                pixel = std::max(pixel, value << 16 | value << 8 | value);
                if (value > 10) {
                    left = std::min(left, toX), right = std::max(right, toX);
                    top = std::min(top, toY), bottom = std::max(bottom, toY);
                }
            }
        }
        x += double(glyph->linearHoriAdvance) / 65536;
    }
    FT_Done_Face(face);
    if (right < left)
        return std::nullopt;
    return Cut(all, left, top, right - left + 1, bottom - top + 1);
}

// "Arch Linux"
static std::string SystemName()
{
    for (auto const* path : { "/etc/os-release", "/usr/lib/os-release" }) {
        std::ifstream file(path);
        for (std::string line; std::getline(file, line);) {
            if (!line.starts_with("NAME="))
                continue;
            auto name = line.substr(5);
            std::erase_if(name, [](char c) { return c == '"' || c == '\'' || std::uint8_t(c) < ' '; });
            if (!name.empty() && name.size() < 60)
                return name;
        }
    }
    return "Linux";
}

static fs::path FindFont(fs::path const& directory)
{
    for (auto const* name : { "segoeui.ttf", "tahoma.ttf" }) {
        if (fs::exists(directory / name))
            return directory / name;
    }
    return {};
}

static void Add(Pictures& result, char const* name, std::optional<Picture> picture)
{
    if (picture)
        result.pictures[name] = std::move(*picture);
}

// Where the parts are in pictures of the originals, all of them 640x480
static bool Add2000(Pictures& result, fs::path const& pictures)
{
    auto const screen = Load(pictures / "BootScreen.png");
    if (!screen || screen->width != 640 || screen->height != 480)
        return false;
    Add(result, "logo", Cut(*screen, 118, 44, 392, 314));
    Add(result, "name", Cut(*screen, 510, 14, 114, 20));
    Add(result, "band", Cut(*screen, 0, 416, 640, 10));
    Add(result, "foot", Cut(*screen, 196, 436, 247, 33));
    return true;
}

static bool AddXp(Pictures& result, fs::path const& pictures, bool isVista)
{
    auto screen = Load(pictures / "BootScreen.png");
    auto blocks = Load(pictures / "BootBlocks.png");
    if (!screen || !blocks || screen->width != 640 || screen->height != 480)
        return false;
    // This color is black when the picture is shown.
    std::ranges::replace(screen->pixels, 0x201a15u, 0u);
    if (isVista) {
        Add(result, "bar", Cut(*screen, 257, 353, 122, 11));
        Add(result, "text", Cut(*screen, 253, 389, 131, 12));
    } else {
        Add(result, "logo", Cut(*screen, 209, 123, 246, 146));
        Add(result, "bar", Cut(*screen, 255, 351, 126, 15));
        Add(result, "text", Cut(*screen, 22, 450, 200, 11));
        Add(result, "name", Cut(*screen, 546, 447, 73, 13));
    }
    Add(result, "blocks", std::move(blocks));
    return true;
}

static bool AddSeven(Pictures& result, fs::path const& pictures, fs::path const& font)
{
    auto flag = Load(pictures / "BootFlag.png");
    if (!flag || flag->height % flag->width != 0)
        return false;
    Add(result, "flag", std::move(flag));
    Add(result, "title", Write(font, 24, "Starting Windows", 255));
    Add(result, "text", Write(font, 14.5, "\xc2\xa9 Microsoft Corporation", 127));
    return true;
}

// Without an import: the name of the system, and a bar like that of XP
static void AddPlain(Pictures& result, fs::path const& font)
{
    result.edition.clear();
    Add(result, "logo", Write(font, 48, SystemName(), 240));
    Picture bar { 126, 15, std::vector<std::uint32_t>(126 * 15) };
    Picture blocks { 22, 9, std::vector<std::uint32_t>(22 * 9) };
    for (int y = 0; y < bar.height; ++y) {
        for (int x = 0; x < bar.width; ++x) {
            bool const isCorner = (x == 0 || x == bar.width - 1) && (y == 0 || y == bar.height - 1);
            if (!isCorner && (x == 0 || y == 0 || x == bar.width - 1 || y == bar.height - 1))
                bar.pixels[std::size_t(y * bar.width + x)] = 0xb0b0b0;
        }
    }
    for (int y = 0; y < blocks.height; ++y) {
        for (int x = 0; x < blocks.width; ++x) {
            if (x % 8 < 6)
                blocks.pixels[std::size_t(y * blocks.width + x)] = y < 4 ? 0x7096e8 : 0x3a6ea5;
        }
    }
    Add(result, "bar", std::move(bar));
    Add(result, "blocks", std::move(blocks));
}

int main(int argc, char** argv)
{
    if (argc != 5 && argc != 6) {
        std::fputs("usage: MakeBootScreen EDITION PICTURES FONTS FILE [SETTINGS]\n", stderr);
        return 2;
    }
    fs::path const pictures = argv[2], file = argv[4];
    auto const font = FindFont(argv[3]);
    Pictures result;
    result.edition = argv[1];
    bool isThere = false;
    try {
        if (result.edition == "2000")
            isThere = Add2000(result, pictures);
        else if (result.edition == "XP" || result.edition == "Vista")
            isThere = AddXp(result, pictures, result.edition == "Vista");
        else if (result.edition == "7")
            isThere = AddSeven(result, pictures, font);
    } catch (std::exception const& error) {
        std::fprintf(stderr, "MakeBootScreen: %s\n", error.what());
        result.pictures.clear();
    }
    if (!isThere)
        AddPlain(result, font);
    if (argc == 6) {
        // [Monitor DP-2] Mode=1920x1080@200000
        std::string const start = "Monitor ";
        auto const settings = Vitre::ConfigFile::Load(argv[5]).value_or(Vitre::ConfigFile {});
        for (auto const& group : settings.Sections()) {
            Vitre::Boot::Mode mode;
            if (group.starts_with(start) && group.find(' ', start.size()) == std::string::npos && std::sscanf(settings.Get(group, "Mode").value_or("").c_str(), "%dx%d@%d", &mode.width, &mode.height, &mode.refresh) == 3)
                result.modes[group.substr(start.size())] = mode;
        }
    }
    // Whoever reads it never sees half of it.
    auto const next = fs::path(file.string() + ".new");
    std::error_code ec;
    if (!result.Write(next) || (fs::rename(next, file, ec), ec)) {
        std::fprintf(stderr, "MakeBootScreen: %s cannot be written\n", file.c_str());
        fs::remove(next, ec);
        return 1;
    }
    return 0;
}
