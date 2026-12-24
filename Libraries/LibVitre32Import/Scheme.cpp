// SPDX-License-Identifier: BSD-2-Clause
#include "Scheme.h"

#include <cstdio>
#include <cstdlib>
#include <format>

namespace Vitre32::Import {

static constexpr std::size_t FontSize = 92; // of LOGFONTW

// Such as "Tahoma,-11,700,0": the name, the height in pixels, the weight and
// whether it is italic.
static std::string ReadFont(Bytes data)
{
    return std::format("{},{},{},{}", FromUtf16(data, 28, 32), data.I32(0), data.I32(16), data.U8(20) ? 1 : 0);
}

static std::string ColorText(unsigned r, unsigned g, unsigned b) { return std::format("#{:02x}{:02x}{:02x}", r & 255, g & 255, b & 255); }

ConfigFile ReadScheme(std::string const& name, Bytes data)
{
    // A version, then NONCLIENTMETRICSW, the font of icons and the colors.
    if (data.U16(0) != 2)
        throw Error("a scheme has an unknown version");
    ConfigFile file;
    file.Set("Theme", "Name", name);
    std::size_t at = 8;
    auto const number = [&](char const* key) {
        file.Set("Metrics", key, std::to_string(data.I32(at)));
        at += 4;
    };
    auto const font = [&](char const* key) {
        file.Set("Fonts", key, ReadFont(data.From(at)));
        at += FontSize;
    };
    number("BorderWidth");
    number("ScrollWidth");
    number("ScrollHeight");
    number("CaptionWidth");
    number("CaptionHeight");
    font("Caption");
    number("SmCaptionWidth");
    number("SmCaptionHeight");
    font("SmCaption");
    number("MenuWidth");
    number("MenuHeight");
    font("Menu");
    font("Status");
    font("Message");
    font("Icon");
    for (auto const* color : SystemColorNames) {
        if (at + 4 > data.Size())
            break; // older schemes have fewer
        file.Set("Colors", color, ColorText(data.U8(at), data.U8(at + 1), data.U8(at + 2)));
        at += 4;
    }
    return file;
}

ConfigFile ReadDefaultScheme(std::string const& name, SetupInf const& inf)
{
    ConfigFile file;
    file.Set("Theme", "Name", name);
    for (auto const* color : SystemColorNames) {
        auto const text = inf.Text("Control Panel\\Colors", color);
        unsigned r = 0, g = 0, b = 0;
        if (text && std::sscanf(text->c_str(), "%u %u %u", &r, &g, &b) == 3)
            file.Set("Colors", color, ColorText(r, g, b));
    }
    static constexpr char const* metrics = "Control Panel\\Desktop\\WindowMetrics";
    for (auto const* key : { "BorderWidth", "ScrollWidth", "ScrollHeight", "CaptionWidth", "CaptionHeight", "SmCaptionWidth", "SmCaptionHeight", "MenuWidth", "MenuHeight", "IconSpacing", "IconVerticalSpacing" }) {
        if (auto const text = inf.Text(metrics, key)) {
            int const value = std::atoi(text->c_str());
            // Negative numbers count twentieths of a point, at 96 dots per inch.
            file.Set("Metrics", key, std::to_string(value < 0 ? -value / 15 : value));
        }
    }
    for (auto const* key : { "Caption", "SmCaption", "Menu", "Status", "Message", "Icon" }) {
        for (auto const& value : inf.Values()) {
            if (EqualsIgnoringCase(value.key, metrics) && EqualsIgnoringCase(value.name, std::string(key) + "Font") && value.binary.size() >= FontSize)
                file.Set("Fonts", key, ReadFont(value.binary));
        }
    }
    return file;
}

}
