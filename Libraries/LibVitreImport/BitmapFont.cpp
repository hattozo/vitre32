// SPDX-License-Identifier: BSD-2-Clause
#include "BitmapFont.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <utility>

namespace Vitre::Import {

static BitmapFont ReadFnt(Bytes data)
{
    auto const version = data.U16(0);
    if ((version != 0x200 && version != 0x300) || data.U16(66) & 1)
        throw Error("a font is not made of pixels");
    BitmapFont font;
    font.points = data.U16(68);
    font.ascent = data.U16(74);
    font.leading = data.U16(76);
    font.height = data.U16(88);
    font.isForConsole = data.U8(85) == 255;
    int const first = data.U8(95);
    int const last = data.U8(96);
    if (font.height < 1 || font.height > 128 || font.ascent > font.height || font.leading >= font.height || last < first)
        throw Error("a font has impossible measures");
    std::size_t const table = version == 0x200 ? 118 : 148;
    std::size_t const entry = version == 0x200 ? 4 : 6;
    for (int character = first; character <= last; ++character) {
        auto const at = table + entry * std::size_t(character - first);
        BitmapFont::Glyph glyph;
        glyph.character = std::uint8_t(character);
        glyph.width = data.U16(at);
        std::size_t const offset = version == 0x200 ? data.U16(at + 2) : data.U32(at + 2);
        if (glyph.width > 256)
            throw Error("a font has impossible measures");
        // Column after column, each eight pixels wide.
        auto const columns = std::size_t((glyph.width + 7) / 8);
        auto const bits = data.Slice(offset, columns * std::size_t(font.height));
        glyph.pixels.resize(std::size_t(glyph.width * font.height));
        for (int y = 0; y < font.height; ++y) {
            for (int x = 0; x < glyph.width; ++x)
                glyph.pixels[std::size_t(y * glyph.width + x)] = bits.U8(std::size_t(x / 8 * font.height + y)) >> (7 - x % 8) & 1;
        }
        font.glyphs.push_back(std::move(glyph));
    }
    // Characters that the font lacks have the block of its default character.
    // Without them, programs take another font or write "..." instead.
    if (std::size_t const missing = data.U8(97); missing < font.glyphs.size()) {
        auto const block = font.glyphs[missing];
        if (std::find(block.pixels.begin(), block.pixels.end(), true) != block.pixels.end())
            std::erase_if(font.glyphs, [&](auto const& glyph) { return glyph.character >= 0x7f && glyph.width == block.width && glyph.pixels == block.pixels; });
    }
    return font;
}

std::vector<BitmapFont> ReadFon(Bytes data)
{
    // A program for 16-bit Windows ("NE") that only has resources.
    if (!data.StartsWith("MZ"))
        throw Error("this is no font file");
    std::size_t const header = data.U32(0x3c);
    if (!data.From(header).StartsWith("NE"))
        throw Error("this is no font file");
    std::size_t at = header + data.U16(header + 0x24);
    int const shift = data.U16(at);
    if (shift > 16)
        throw Error("a font file has an impossible alignment");
    at += 2;
    std::vector<BitmapFont> fonts;
    while (int const type = data.U16(at)) {
        int const count = data.U16(at + 2);
        at += 8;
        for (int i = 0; i < count; ++i, at += 12) {
            if (type == 0x8008)
                fonts.push_back(ReadFnt(data.Slice(std::size_t(data.U16(at)) << shift, std::size_t(data.U16(at + 2)) << shift)));
            if (fonts.size() > 64)
                throw Error("a font file has too many sizes");
        }
    }
    return fonts;
}

BitmapFont Emboldened(BitmapFont const& font)
{
    auto bold = font;
    for (auto& glyph : bold.glyphs) {
        auto const thin = glyph;
        glyph.width += !font.isForConsole;
        glyph.pixels.assign(std::size_t(glyph.width * font.height), false);
        for (int y = 0; y < font.height; ++y) {
            for (int x = 0; x < thin.width; ++x) {
                if (!thin.pixels[std::size_t(y * thin.width + x)])
                    continue;
                glyph.pixels[std::size_t(y * glyph.width + x)] = true;
                if (x + 1 < glyph.width)
                    glyph.pixels[std::size_t(y * glyph.width + x + 1)] = true;
            }
        }
    }
    return bold;
}

namespace {

class Table {
public:
    Table& U8(int value)
    {
        data += char(value);
        return *this;
    }
    Table& U16(int value) { return U8(value >> 8 & 255).U8(value & 255); }
    Table& U32(std::uint32_t value) { return U16(int(value >> 16)).U16(int(value & 0xffff)); }
    Table& Pad(std::size_t to)
    {
        while (data.size() % to)
            data += '\0';
        return *this;
    }
    std::string data;
};

int ToUnicode(int character, bool isForConsole)
{
    if (isForConsole) {
        // Code page 437, with the pictures that it has for control characters
        static constexpr std::array<int, 31> low {
            0x263a, 0x263b, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25d8, 0x25cb, 0x25d9, 0x2642, 0x2640, 0x266a, 0x266b, 0x263c, 0x25ba,
            0x25c4, 0x2195, 0x203c, 0xb6, 0xa7, 0x25ac, 0x21a8, 0x2191, 0x2193, 0x2192, 0x2190, 0x221f, 0x2194, 0x25b2, 0x25bc };
        static constexpr std::array<int, 128> rest {
            0xc7, 0xfc, 0xe9, 0xe2, 0xe4, 0xe0, 0xe5, 0xe7, 0xea, 0xeb, 0xe8, 0xef, 0xee, 0xec, 0xc4, 0xc5,
            0xc9, 0xe6, 0xc6, 0xf4, 0xf6, 0xf2, 0xfb, 0xf9, 0xff, 0xd6, 0xdc, 0xa2, 0xa3, 0xa5, 0x20a7, 0x192,
            0xe1, 0xed, 0xf3, 0xfa, 0xf1, 0xd1, 0xaa, 0xba, 0xbf, 0x2310, 0xac, 0xbd, 0xbc, 0xa1, 0xab, 0xbb,
            0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
            0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f, 0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
            0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b, 0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
            0x3b1, 0xdf, 0x393, 0x3c0, 0x3a3, 0x3c3, 0xb5, 0x3c4, 0x3a6, 0x398, 0x3a9, 0x3b4, 0x221e, 0x3c6, 0x3b5, 0x2229,
            0x2261, 0xb1, 0x2265, 0x2264, 0x2320, 0x2321, 0xf7, 0x2248, 0xb0, 0x2219, 0xb7, 0x221a, 0x207f, 0xb2, 0x25a0, 0xa0 };
        return character == 0 ? 0 : character < 0x20 ? low[std::size_t(character - 1)] : character == 0x7f ? 0x2302 : character < 0x80 ? character : rest[std::size_t(character - 0x80)];
    }
    static constexpr std::array<int, 32> high { 0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
        0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178 };
    return character >= 0x80 && character < 0xa0 ? high[std::size_t(character - 0x80)] : character;
}

std::uint32_t Checksum(std::string const& data)
{
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < data.size(); ++i)
        sum += std::uint32_t(std::uint8_t(data[i])) << (24 - 8 * (i % 4));
    return sum;
}

}

void WriteTrueType(BitmapFont const& font, std::string const& family, bool bold, std::filesystem::path const& path)
{
    static constexpr int unit = 64; // of a pixel
    int const em = (font.height - font.leading) * unit;
    int const descent = (font.height - font.ascent) * unit;

    // The first glyph is for what is missing, here an empty one.
    Table glyf;
    Table loca;
    Table hmtx;
    loca.U32(0).U32(0);
    hmtx.U16(font.glyphs.empty() ? em / 2 : font.glyphs.front().width * unit).U16(0);
    int widest = 0;
    int mostPoints = 0;
    int mostContours = 0;
    std::map<int, int> characters; // to the number of the glyph
    int number = 1;
    for (auto const& glyph : font.glyphs) {
        struct Run {
            int x0, x1, y0, y1;
        };
        std::vector<Run> runs;
        for (int y = 0; y < font.height; ++y) {
            for (int x = 0; x < glyph.width; ++x) {
                if (!glyph.pixels[std::size_t(y * glyph.width + x)])
                    continue;
                int const from = x;
                while (x < glyph.width && glyph.pixels[std::size_t(y * glyph.width + x)])
                    ++x;
                runs.push_back({ from * unit, x * unit, (font.ascent - y - 1) * unit, (font.ascent - y) * unit });
            }
        }
        int left = 0;
        if (!runs.empty()) {
            left = std::min_element(runs.begin(), runs.end(), [](auto const& a, auto const& b) { return a.x0 < b.x0; })->x0;
            int const right = std::max_element(runs.begin(), runs.end(), [](auto const& a, auto const& b) { return a.x1 < b.x1; })->x1;
            glyf.U16(int(runs.size())).U16(left).U16(runs.back().y0).U16(right).U16(runs.front().y1);
            for (std::size_t i = 0; i < runs.size(); ++i)
                glyf.U16(int(4 * i + 3));
            glyf.U16(0);
            for (std::size_t i = 0; i < 4 * runs.size(); ++i)
                glyf.U8(1); // on the outline, with 16-bit distances
            // Clockwise from the lower left corner
            int before = 0;
            for (auto const& run : runs) {
                for (int const x : { run.x0, run.x0, run.x1, run.x1 })
                    glyf.U16(x - std::exchange(before, x));
            }
            before = 0;
            for (auto const& run : runs) {
                for (int const y : { run.y0, run.y1, run.y1, run.y0 })
                    glyf.U16(y - std::exchange(before, y));
            }
            glyf.Pad(4);
        }
        loca.U32(std::uint32_t(glyf.data.size()));
        hmtx.U16(glyph.width * unit).U16(left);
        widest = std::max(widest, glyph.width * unit);
        mostContours = std::max(mostContours, int(runs.size()));
        mostPoints = std::max(mostPoints, int(4 * runs.size()));
        if (int const unicode = ToUnicode(glyph.character, font.isForConsole))
            characters[unicode] = number;
        ++number;
    }

    std::map<std::string, std::string> tables;
    Table head;
    head.U32(0x10000).U32(0x10000).U32(0).U32(0x5f0f3cf5).U16(3).U16(em).U32(0).U32(0).U32(0).U32(0);
    head.U16(0).U16(-descent).U16(widest).U16(font.ascent * unit).U16(bold ? 1 : 0).U16(6).U16(2).U16(1).U16(0);
    tables["head"] = head.data;
    Table hhea;
    hhea.U32(0x10000).U16(font.ascent * unit).U16(-descent).U16(0).U16(widest).U16(0).U16(0).U16(widest).U16(1);
    for (int i = 0; i < 7; ++i)
        hhea.U16(0);
    hhea.U16(number);
    tables["hhea"] = hhea.data;
    Table maxp;
    maxp.U32(0x10000).U16(number).U16(mostPoints).U16(mostContours).U16(0).U16(0).U16(1);
    for (int const value : { 0, 0, 0, 0, 16, 0, 0, 0 })
        maxp.U16(value);
    tables["maxp"] = maxp.data;
    Table os2;
    os2.U16(3).U16(em / 2).U16(bold ? 700 : 400).U16(5).U16(0);
    for (int i = 0; i < 10; ++i)
        os2.U16(0);
    os2.U16(0); // family class
    for (int i = 0; i < 10; ++i)
        os2.U8(0);
    os2.U32(1).U32(0).U32(0).U32(0).U32(0x20202020).U16(bold ? 0x20 : 0x40);
    os2.U16(characters.empty() ? 0 : characters.begin()->first).U16(characters.empty() ? 0 : characters.rbegin()->first);
    os2.U16(font.ascent * unit).U16(-descent).U16(0).U16(font.ascent * unit).U16(descent).U32(1).U32(0).U16(0).U16(0).U16(0).U16(32).U16(0);
    tables["OS/2"] = os2.data;
    tables["hmtx"] = hmtx.data;
    tables["loca"] = loca.data;
    tables["glyf"] = glyf.data;

    // One segment for each character, and the one that ends the list.
    auto const segments = int(characters.size()) + 1;
    int power = 1;
    int exponent = 0;
    for (; power * 2 <= segments; power *= 2)
        ++exponent;
    Table cmap;
    cmap.U16(0).U16(1).U16(3).U16(1).U32(12).U16(4).U16(16 + 8 * segments).U16(0);
    cmap.U16(2 * segments).U16(2 * power).U16(exponent).U16(2 * (segments - power));
    for (auto const& [unicode, glyph] : characters)
        cmap.U16(unicode);
    cmap.U16(0xffff).U16(0);
    for (auto const& [unicode, glyph] : characters)
        cmap.U16(unicode);
    cmap.U16(0xffff);
    for (auto const& [unicode, glyph] : characters)
        cmap.U16(glyph - unicode);
    cmap.U16(1);
    for (int i = 0; i < segments; ++i)
        cmap.U16(0);
    tables["cmap"] = cmap.data;

    std::string const style = bold ? "Bold" : "Regular";
    std::string compact;
    for (char const c : family)
        compact += c == ' ' ? "" : std::string(1, c);
    std::string const names[] = { family, style, "Vitre32 " + family + " " + style, family + (bold ? " Bold" : ""), "Version 1.0", compact + "-" + style };
    Table name;
    Table text;
    name.U16(0).U16(6).U16(6 + 6 * 12);
    for (int i = 0; i < 6; ++i) {
        name.U16(3).U16(1).U16(0x409).U16(i + 1).U16(int(2 * names[i].size())).U16(int(text.data.size()));
        for (char const c : names[i])
            text.U16(std::uint8_t(c));
    }
    tables["name"] = name.data + text.data;
    Table post;
    post.U32(0x30000).U32(0).U16(-unit).U16(unit).U32(font.isForConsole ? 1 : 0).U32(0).U32(0).U32(0).U32(0);
    tables["post"] = post.data;
    // Does nothing, but keeps FreeType from adjusting the outlines by itself.
    tables["prep"] = std::string("\xb0\x00\x21\xb0\x00\x21\xb0\x00\x21\xb0\x00\x21", 12);

    Table out;
    int const count = int(tables.size());
    power = 1;
    exponent = 0;
    for (; power * 2 <= count; power *= 2)
        ++exponent;
    out.U32(0x10000).U16(count).U16(16 * power).U16(exponent).U16(16 * (count - power));
    auto offset = std::uint32_t(12 + 16 * count);
    Table body;
    for (auto const& [tag, data] : tables) {
        out.data += tag;
        out.U32(Checksum(data)).U32(offset + std::uint32_t(body.data.size())).U32(std::uint32_t(data.size()));
        body.data += data;
        body.Pad(4);
    }
    out.data += body.data;
    std::ofstream file(path, std::ios::binary);
    if (!file.write(out.data.data(), std::streamsize(out.data.size())).flush())
        throw Error("could not write " + path.string());
}

}
