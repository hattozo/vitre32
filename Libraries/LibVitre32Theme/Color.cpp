// SPDX-License-Identifier: BSD-2-Clause
#include "Color.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace Vitre32 {

std::optional<Color> Color::Parse(std::string_view text)
{
    static constexpr struct {
        std::string_view name;
        std::uint32_t rgb;
    } names[] = {
        { "black", 0x000000 }, { "white", 0xffffff }, { "red", 0xff0000 }, { "green", 0x008000 },
        { "blue", 0x0000ff }, { "yellow", 0xffff00 }, { "magenta", 0xff00ff }, { "cyan", 0x00ffff },
        { "orange", 0xffa500 }, { "gray", 0x808080 }
    };
    // Some of SerenityOS's themes say "#black".
    auto const name = text.starts_with('#') ? text.substr(1) : text;
    for (auto const& entry : names) {
        if (name == entry.name)
            return FromRgb(entry.rgb);
    }

    if (!text.starts_with('#'))
        return {};
    text.remove_prefix(1);
    if (text.size() != 3 && text.size() != 6 && text.size() != 8)
        return {};
    std::uint32_t value = 0;
    auto const* end = text.data() + text.size();
    auto const [ptr, ec] = std::from_chars(text.data(), end, value, 16);
    if (ec != std::errc {} || ptr != end)
        return {};

    if (text.size() == 3)
        return Color { std::uint8_t((value >> 8 & 15) * 17), std::uint8_t((value >> 4 & 15) * 17), std::uint8_t((value & 15) * 17), 255 };
    if (text.size() == 6)
        return FromRgb(value);
    auto color = FromRgb(value >> 8);
    color.a = std::uint8_t(value);
    return color;
}

std::string Color::ToString() const
{
    char buffer[10];
    if (a == 255)
        std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", r, g, b);
    else
        std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x%02x", r, g, b, a);
    return buffer;
}

static std::uint8_t Scale(std::uint8_t channel, float amount)
{
    return std::uint8_t(std::clamp(float(channel) * amount, 0.0f, 255.0f));
}

Color Color::Darkened(float amount) const { return { Scale(r, amount), Scale(g, amount), Scale(b, amount), a }; }
Color Color::Lightened(float amount) const { return Darkened(amount); }

Color Color::ToGrayscale() const
{
    auto const gray = std::uint8_t(std::lround(float(r) * 0.2126f + float(g) * 0.7152f + float(b) * 0.0722f));
    return { gray, gray, gray, a };
}

Color Color::MixedWith(Color other, float weight) const
{
    auto const mix = [&](std::uint8_t from, std::uint8_t to) {
        return std::uint8_t(std::lround(float(from) + (float(to) - float(from)) * weight));
    };
    return { mix(r, other.r), mix(g, other.g), mix(b, other.b), mix(a, other.a) };
}

}
