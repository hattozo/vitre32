// SPDX-License-Identifier: BSD-2-Clause
#include "FontWidths.h"

#include <algorithm>
#include <map>

namespace Vitre::Import {

namespace {

// These files have the highest byte first.
int Number(Bytes const& data, std::size_t offset) { return data.U8(offset) << 8 | data.U8(offset + 1); }
std::uint32_t LongNumber(Bytes const& data, std::size_t offset) { return std::uint32_t(Number(data, offset)) << 16 | std::uint32_t(Number(data, offset + 2)); }

void SetNumber(std::vector<std::uint8_t>& data, std::size_t offset, int value)
{
    data.at(offset) = std::uint8_t(value >> 8);
    data.at(offset + 1) = std::uint8_t(value);
}

void SetLongNumber(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value)
{
    SetNumber(data, offset, int(value >> 16));
    SetNumber(data, offset + 2, int(value & 0xffff));
}

std::uint32_t Sum(Bytes const& data)
{
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < data.Size(); ++i)
        sum += std::uint32_t(data.U8(i)) << (24 - i % 4 * 8);
    return sum;
}

struct Table {
    std::size_t entry;
    std::size_t offset;
    std::size_t size;
};

}

std::vector<std::uint8_t> WithDeviceWidths(Bytes font)
{
    std::vector<std::uint8_t> result(font.Data(), font.Data() + font.Size());
    std::map<std::string, Table> tables;
    if (font.Size() < 12 || LongNumber(font, 0) != 0x00010000)
        return result; // several fonts in one file, or another format
    for (int i = 0; i < Number(font, 4); ++i) {
        std::size_t const entry = 12 + 16 * std::size_t(i);
        std::string tag;
        for (std::size_t j = 0; j < 4; ++j)
            tag.push_back(char(font.U8(entry + j)));
        tables[tag] = { entry, LongNumber(font, entry + 8), LongNumber(font, entry + 12) };
    }
    for (auto const* needed : { "hdmx", "hmtx", "hhea", "head", "maxp" }) {
        if (!tables.contains(needed))
            return result;
    }
    auto const table = [&](char const* name) { return font.Slice(tables[name].offset, tables[name].size); };
    auto const device = table("hdmx");
    auto const metrics = table("hmtx");
    int const units = Number(table("head"), 18);
    int const glyphs = Number(table("maxp"), 4);
    // The last width is also that of all glyphs that follow.
    int const widths = Number(table("hhea"), 34) - 1;
    std::size_t const stride = LongNumber(device, 4);
    if (units < 16 || widths > glyphs || stride < std::size_t(glyphs) + 2)
        return result;

    std::map<int, Bytes> sizes;
    for (int i = 0; i < Number(device, 2); ++i) {
        auto const record = device.Slice(8 + std::size_t(i) * stride, std::size_t(glyphs) + 2);
        sizes.emplace(record.U8(0), record.From(2));
    }
    auto const at = tables["hmtx"].offset;
    for (int glyph = 0; glyph < widths; ++glyph) {
        auto const offset = 4 * std::size_t(glyph);
        int const width = Number(metrics, offset);
        int least = 0;
        int most = 0xffff;
        // The more important ones first
        for (int const size : { 12, 16, 15, 13, 11, 17, 19, 21, 24 }) {
            auto const found = sizes.find(size);
            if (found == sizes.end())
                continue;
            // With a bit of space, as FreeType rounds on the way, too
            int const pixels = found->second.U8(std::size_t(glyph));
            int const from = ((2 * pixels - 1) * units + 2 * size - 1) / (2 * size) + 1;
            int const to = ((2 * pixels + 1) * units - 1) / (2 * size) - 1;
            if (pixels == 0 || std::max(from, least) > std::min(to, most))
                continue;
            least = std::max(from, least);
            most = std::min(to, most);
        }
        int const wanted = std::clamp(width, least, most);
        if (wanted == width || width == 0 || std::abs(wanted - width) > units / 16)
            continue;
        SetNumber(result, at + offset, wanted);
        SetNumber(result, at + offset + 2, Number(metrics, offset + 2) + (wanted - width) / 2);
    }

    auto const seal = [&](char const* name) { SetLongNumber(result, tables[name].entry + 4, Sum(Bytes(result).Slice(tables[name].offset, tables[name].size))); };
    seal("hmtx");
    // Of the whole file, counted without this number itself
    auto const whole = tables["head"].offset + 8;
    font.Slice(whole, 4);
    SetLongNumber(result, whole, 0);
    SetLongNumber(result, whole, 0xB1B0AFBA - Sum(result));
    return result;
}

}
