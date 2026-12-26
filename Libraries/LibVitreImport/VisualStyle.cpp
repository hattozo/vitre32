// SPDX-License-Identifier: BSD-2-Clause
#include "VisualStyle.h"

#include "BinaryStyle.h"
#include "OldStyle.h"
#include "Image.h"
#include "SetupInf.h"

#include <LibVitreCore/ConfigFile.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

namespace Vitre::Import {

namespace fs = std::filesystem;

static std::string Trimmed(std::string_view text)
{
    while (!text.empty() && std::string_view(" \t\r").find(text.front()) != std::string_view::npos)
        text.remove_prefix(1);
    while (!text.empty() && std::string_view(" \t\r").find(text.back()) != std::string_view::npos)
        text.remove_suffix(1);
    return std::string(text);
}

static std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    return text;
}

// Such files are in UTF-16. Nothing that matters is beyond ASCII.
static std::string ToText(Bytes data)
{
    std::string text;
    for (std::size_t at = 0; at + 2 <= data.Size(); at += 2) {
        auto const c = data.U16(at);
        if (c == 0xfeff)
            continue;
        text += c > 0 && c < 128 ? char(c) : '?';
    }
    return text;
}

static ConfigFile Normalize(std::string const& text)
{
    ConfigFile file;
    std::istringstream lines(text);
    std::string section;
    for (std::string raw; std::getline(lines, raw);) {
        // Comments may follow anything.
        auto const line = Trimmed(std::string_view(raw).substr(0, raw.find(';')));
        if (line.empty())
            continue;
        if (line[0] == '[') {
            section = Lower(line.substr(1, line.find(']') - 1));
            continue;
        }
        auto const equals = line.find('=');
        if (equals != std::string::npos && !section.empty())
            file.Set(section, Lower(Trimmed(line.substr(0, equals))), Trimmed(line.substr(equals + 1)));
    }
    return file;
}

// "Blue\FrameCaption.bmp" is the resource BLUE_FRAMECAPTION_BMP.
static std::string ResourceName(std::string name)
{
    for (auto& c : name)
        c = c == '\\' || c == '.' ? '_' : c >= 'a' && c <= 'z' ? char(c - 32) : c;
    return name;
}

static std::optional<std::uint32_t> ColorOf(std::string const& text)
{
    unsigned r = 0, g = 0, b = 0;
    if (std::sscanf(text.c_str(), "%u %u %u", &r, &g, &b) != 3 && std::sscanf(text.c_str(), "%u, %u, %u", &r, &g, &b) != 3)
        return {};
    return 0xff000000 | (r & 255) << 16 | (g & 255) << 8 | (b & 255);
}

static std::string Hex(std::uint32_t color)
{
    char text[16];
    std::snprintf(text, sizeof text, "#%06x", color & 0xffffff);
    return text;
}

// "Trebuchet MS, 10, bold" in points becomes "Trebuchet MS,-13,700,0".
static std::string FontOf(std::string const& text)
{
    std::istringstream parts(text);
    std::string name, size, word;
    std::getline(parts, name, ',');
    std::getline(parts, size, ',');
    bool bold = false;
    bool italic = false;
    while (std::getline(parts, word, ',')) {
        bold = bold || Lower(Trimmed(word)) == "bold";
        italic = italic || Lower(Trimmed(word)) == "italic";
    }
    int const pixels = int(std::lround(std::atof(size.c_str()) * 96 / 72));
    return Trimmed(name) + ",-" + std::to_string(std::max(pixels, 1)) + (bold ? ",700," : ",400,") + (italic ? "1" : "0");
}

static ConfigFile SchemeOf(ConfigFile const& style, std::string const& name, std::string const& skin)
{
    ConfigFile scheme;
    scheme.Set("Theme", "Name", name);
    scheme.Set("Style", "Skin", skin);
    static constexpr std::pair<char const*, char const*> colors[] = {
        { "Window", "window" }, { "Menu", "menu" }, { "Background", "background" }, { "ButtonFace", "btnface" }, { "Hilight", "highlight" },
        { "ActiveTitle", "activecaption" }, { "TitleText", "captiontext" }, { "InactiveTitle", "inactivecaption" }, { "InactiveTitleText", "inactivecaptiontext" },
        { "GradientActiveTitle", "gradientactivecaption" }, { "GradientInactiveTitle", "gradientinactivecaption" }, { "HilightText", "highlighttext" },
        { "ButtonShadow", "btnshadow" }, { "GrayText", "graytext" }, { "ButtonHilight", "btnhighlight" }, { "ButtonDkShadow", "dkshadow3d" }, { "ButtonLight", "light3d" },
        { "Scrollbar", "btnface" }, { "ActiveBorder", "btnface" }, { "InactiveBorder", "btnface" }
    };
    for (auto const& [to, from] : colors) {
        if (auto const color = ColorOf(style.Get("sysmetrics", from).value_or("")))
            scheme.Set("Colors", to, Hex(*color));
    }
    for (auto const& [to, color] : { std::pair { "MenuText", "#000000" }, { "WindowText", "#000000" }, { "ButtonText", "#000000" }, { "WindowFrame", "#000000" }, { "InfoText", "#000000" }, { "InfoWindow", "#ffffe1" }, { "HotTrackingColor", "#000080" }, { "AppWorkSpace", "#808080" } })
        scheme.Set("Colors", to, color);
    auto const number = [&](char const* key, int fallback) { return std::to_string(style.GetInt("sysmetrics", key).value_or(fallback)); };
    scheme.Set("Metrics", "BorderWidth", "1");
    scheme.Set("Metrics", "ScrollWidth", number("scrollbarwidth", 17));
    scheme.Set("Metrics", "ScrollHeight", number("scrollbarheight", 17));
    scheme.Set("Metrics", "CaptionHeight", number("captionbarheight", 25));
    scheme.Set("Metrics", "CaptionWidth", number("captionbarheight", 25));
    scheme.Set("Metrics", "SmCaptionHeight", number("smcaptionbarheight", 17));
    scheme.Set("Metrics", "SmCaptionWidth", number("smcaptionbarwidth", 17));
    scheme.Set("Metrics", "MenuHeight", "19");
    scheme.Set("Metrics", "MenuWidth", "18");
    for (auto const& [to, from] : { std::pair { "Caption", "captionfont" }, { "SmCaption", "smallcaptionfont" }, { "Menu", "menufont" }, { "Status", "statusfont" }, { "Message", "msgboxfont" }, { "Icon", "icontitlefont" } }) {
        if (auto const font = style.Get("sysmetrics", from))
            scheme.Set("Fonts", to, FontOf(*font));
    }
    return scheme;
}

// "Tahoma, 8, bold" in [SysMetrics] becomes "Tahoma,-11,bold", in the same place:
// the spaces make room for it. Lines without enough of them stay as they are.
static void SetPixelSizes(std::vector<std::uint8_t>& data, std::size_t start, std::size_t size)
{
    std::string text; // by letters of UTF-16
    for (std::size_t at = 0; at + 2 <= size; at += 2)
        text += data[start + at + 1] == 0 ? char(data[start + at]) : '?';
    std::string section;
    for (std::size_t from = 0; from < text.size();) {
        auto const end = std::min(text.find_first_of("\r\n", from), text.size());
        auto const line = text.substr(from, end - from);
        auto const plain = Trimmed(std::string_view(line).substr(0, line.find(';')));
        if (plain.starts_with('['))
            section = Lower(plain);
        auto const equals = plain.find('=');
        if (section == "[sysmetrics]" && equals != std::string::npos && Lower(Trimmed(plain.substr(0, equals))).ends_with("font")) {
            std::istringstream parts(plain.substr(equals + 1));
            std::string made = Trimmed(plain.substr(0, equals)) + "=";
            std::string part;
            for (int i = 0; std::getline(parts, part, ','); ++i) {
                part = Trimmed(part);
                if (int const points = i == 1 ? std::atoi(part.c_str()) : 0; points > 0)
                    part = "-" + std::to_string(std::lround(points * 96 / 72.0));
                made += (i ? "," : "") + part;
            }
            if (made.size() <= line.size()) {
                made.resize(line.size(), ' ');
                for (std::size_t i = 0; i < made.size(); ++i) {
                    data[start + 2 * (from + i)] = std::uint8_t(made[i]);
                    data[start + 2 * (from + i) + 1] = 0;
                }
            }
        }
        from = end + 1;
    }
}

// A list of names, each with a zero at its end
static std::vector<std::string> NamesIn(PortableExecutable const& program, char const* resource)
{
    std::vector<std::string> names;
    auto const data = program.Find({ 0, resource }, { 1, {} });
    std::string name;
    for (std::size_t at = 0; data && at + 2 <= data->Size() && names.size() < 100; at += 2) {
        if (auto const c = data->U16(at); c)
            name += c < 128 ? char(c) : '?';
        else if (!name.empty())
            names.push_back(std::exchange(name, {}));
    }
    return names;
}

// Names from a style become the names of files.
static std::string FileName(std::string text)
{
    for (auto& c : text)
        c = c == '/' || c == '\\' || std::uint8_t(c) < 32 ? '-' : c;
    while (text.starts_with('.'))
        text.erase(0, 1);
    return text.substr(0, 100);
}

// "Segoe UI Bold, 9, Quality:ClearType" is another way to say "bold".
static std::string FontOfVista(std::string text)
{
    if (auto const at = text.find(" Bold,"); at != std::string::npos)
        text = text.substr(0, at) + text.substr(at + 5) + ", bold";
    return FontOf(text);
}

static ConfigFile SchemeOfVista(ConfigFile const& style, std::string const& name, std::string const& skin)
{
    ConfigFile scheme;
    scheme.Set("Theme", "Name", name);
    scheme.Set("Style", "Skin", skin);
    // Here, the style has all colors of the system.
    static constexpr std::pair<char const*, char const*> colors[] = {
        { "Scrollbar", "scrollbar" }, { "Background", "background" }, { "ActiveTitle", "activecaption" }, { "InactiveTitle", "inactivecaption" }, { "Menu", "menu" },
        { "Window", "window" }, { "WindowFrame", "windowframe" }, { "MenuText", "menutext" }, { "WindowText", "windowtext" }, { "TitleText", "captiontext" },
        { "ActiveBorder", "activeborder" }, { "InactiveBorder", "inactiveborder" }, { "AppWorkSpace", "appworkspace" }, { "Hilight", "highlight" },
        { "HilightText", "highlighttext" }, { "ButtonFace", "btnface" }, { "ButtonShadow", "btnshadow" }, { "GrayText", "graytext" }, { "ButtonText", "btntext" },
        { "InactiveTitleText", "inactivecaptiontext" }, { "ButtonHilight", "btnhighlight" }, { "ButtonDkShadow", "dkshadow3d" }, { "ButtonLight", "light3d" },
        { "InfoText", "infotext" }, { "InfoWindow", "infobk" }, { "ButtonAlternateFace", "buttonalternateface" }, { "HotTrackingColor", "hottracking" },
        { "GradientActiveTitle", "gradientactivecaption" }, { "GradientInactiveTitle", "gradientinactivecaption" }
    };
    for (auto const& [to, from] : colors) {
        if (auto const color = ColorOf(style.Get("sysmetrics", from).value_or("")))
            scheme.Set("Colors", to, Hex(*color));
    }
    static constexpr std::pair<char const*, char const*> metrics[] = {
        { "BorderWidth", "sizingborderwidth" }, { "PaddedBorderWidth", "paddedborderwidth" }, { "ScrollWidth", "scrollbarwidth" }, { "ScrollHeight", "scrollbarheight" },
        { "CaptionWidth", "captionbarwidth" }, { "CaptionHeight", "captionbarheight" }, { "SmCaptionWidth", "smcaptionbarwidth" }, { "SmCaptionHeight", "smcaptionbarheight" },
        { "MenuWidth", "menubarwidth" }, { "MenuHeight", "menubarheight" }
    };
    for (auto const& [to, from] : metrics) {
        if (auto const value = style.GetInt("sysmetrics", from))
            scheme.Set("Metrics", to, std::to_string(*value));
    }
    for (auto const& [to, from] : { std::pair { "Caption", "captionfont" }, { "SmCaption", "smallcaptionfont" }, { "Menu", "menufont" }, { "Status", "statusfont" }, { "Message", "msgboxfont" }, { "Icon", "icontitlefont" } }) {
        if (auto const font = style.Get("sysmetrics", from))
            scheme.Set("Fonts", to, FontOfVista(*font));
    }
    return scheme;
}

static void WriteOriginal(fs::path const& path, std::span<std::uint8_t const> data)
{
    std::ofstream original(path, std::ios::binary | std::ios::trunc);
    original.write(reinterpret_cast<char const*>(data.data()), std::streamsize(data.size()));
    if (!original.flush())
        throw Error("could not write to " + path.string());
}

static std::vector<std::string> ImportStyleOfVista(PortableExecutable const& program, std::string const& id, fs::path const& styles, fs::path const& schemes, StyleOptions const& options)
{
    auto const prefix = Lower(FileName(id));
    auto const skin = prefix + "-normalcolor";
    ImportBinaryStyle(program, options.texts, styles / skin);
    auto const style = ConfigFile::Load(styles / skin / "Style.ini");
    if (!style)
        throw Error("could not read what was written to " + (styles / skin).string());
    fs::create_directories(schemes);
    std::vector<std::string> made;
    for (bool const glass : { true, false }) {
        auto name = FileName(glass ? options.glassName : options.basicName);
        if (name.empty())
            name = glass ? FileName(id) : FileName(id) + " (Basic)";
        auto scheme = SchemeOfVista(*style, name, skin);
        scheme.Set("Style", "Style", FileName(id));
        scheme.Set("Style", "Color", "NormalColor");
        scheme.Set("Style", "Size", "NormalSize");
        scheme.Set("Style", "File", prefix + ".msstyles");
        scheme.Set("Style", "ColorName", "NormalColor");
        scheme.Set("Style", "SizeName", "NormalSize");
        scheme.Set("Style", "Glass", glass ? "true" : "false");
        if (glass && !options.glassColor.empty())
            scheme.Set("Style", "GlassColor", options.glassColor);
        if (!scheme.Save(schemes / (name + ".ini")))
            throw Error("could not write to " + schemes.string());
        made.push_back(name);
    }
    // For Wine, which can't read the format of the original
    WriteOriginal(styles / (prefix + ".msstyles"), MakeOldStyle(styles / skin));
    return made;
}

std::vector<std::string> ImportVisualStyle(PortableExecutable const& program, std::string const& id, fs::path const& styles, fs::path const& schemes, StyleOptions const& options)
{
    if (IsBinaryStyle(program))
        return ImportStyleOfVista(program, id, styles, schemes, options);
    // For each color, a file for each size
    auto const files = NamesIn(program, "FILERESNAMES");
    auto const colors = NamesIn(program, "COLORNAMES");
    auto const sizes = NamesIn(program, "SIZENAMES");
    if (files.empty() || colors.empty() || sizes.empty())
        throw Error("this is no visual style for Windows XP, Vista or 7");
    ConfigFile names;
    if (auto const text = program.Find({ 0, "TEXTFILE" }, { 0, "THEMES_INI" }))
        names = Normalize(ToText(*text));
    auto const shown = [&](std::string const& section, std::string const& fallback) {
        auto const name = names.Get(Lower(section), "displayname").value_or("");
        return name.empty() ? fallback : name;
    };
    auto const title = FileName(shown("documentation", id));
    auto const prefix = Lower(FileName(id));
    std::vector<std::string> made;
    fs::create_directories(schemes);
    for (std::size_t color = 0; color < colors.size(); ++color) {
        auto const skin = prefix + "-" + Lower(FileName(colors[color]));
        auto const directory = styles / skin;
        std::map<std::string, std::string> written; // by their name in the style
        for (std::size_t size = 0; size < sizes.size() && color * sizes.size() + size < files.size(); ++size) {
            auto const text = program.Find({ 0, "TEXTFILE" }, { 0, files[color * sizes.size() + size] });
            if (!text) {
                // Many styles only have the usual size.
                if (size == 0)
                    break;
                continue;
            }
            fs::create_directories(directory);
            auto style = Normalize(ToText(*text));
            for (auto const& section : style.Sections()) {
                for (auto const* key : { "imagefile", "imagefile1", "imagefile2", "imagefile3", "imagefile4", "imagefile5", "glyphimagefile", "stockimagefile" }) {
                    auto const name = style.Get(section, key);
                    if (!name || name->empty())
                        continue;
                    auto const transparent = style.Get(section, "transparentcolor").value_or("");
                    // The same picture may have other transparent parts elsewhere.
                    auto& file = written[Lower(*name) + "|" + (transparent == "255 0 255" ? "" : transparent)];
                    if (file.empty()) {
                        auto const data = program.Find({ PortableExecutable::Bitmap, {} }, { 0, ResourceName(*name) });
                        if (!data) {
                            style.Set(section, key, "");
                            continue;
                        }
                        file = Lower(FileName(ResourceName(*name)));
                        file = std::to_string(written.size()) + "-" + file.substr(file.find('_') + 1);
                        file = file.substr(0, file.rfind('_')) + ".png";
                        auto image = ReadDib(*data);
                        auto const other = ColorOf(transparent);
                        for (auto& pixel : image.pixels) {
                            if ((pixel & 0xffffff) == 0xff00ff || (other && pixel == *other))
                                pixel = 0;
                        }
                        WritePng(image, directory / file);
                    }
                    style.Set(section, key, file);
                }
            }
            auto const colorName = shown("colorscheme." + colors[color], colors[color]);
            auto const sizeName = shown("size." + sizes[size], sizes[size]);
            auto const name = title + " - " + FileName(colorName) + (size == 0 ? "" : " (" + FileName(sizeName) + ")");
            auto const variant = size == 0 ? "" : ":" + Lower(FileName(sizes[size]));
            auto scheme = SchemeOf(style, name, skin + variant);
            scheme.Set("Style", "Style", title);
            scheme.Set("Style", "Color", colorName);
            scheme.Set("Style", "Size", sizeName);
            scheme.Set("Style", "File", prefix + ".msstyles");
            scheme.Set("Style", "ColorName", colors[color]);
            scheme.Set("Style", "SizeName", sizes[size]);
            if (!style.Save(directory / (size == 0 ? "Style.ini" : "Style-" + variant.substr(1) + ".ini")) || !scheme.Save(schemes / (name + ".ini")))
                throw Error("could not write to " + directory.string());
            made.push_back(name);
        }
    }
    if (made.empty())
        throw Error("this visual style has no settings that could be read");
    // Wine can use the original, but takes the sizes of these fonts for pixels.
    std::vector<std::uint8_t> data(program.File().Data(), program.File().Data() + program.File().Size());
    for (auto const& file : files) {
        if (auto const text = program.Find({ 0, "TEXTFILE" }, { 0, file }))
            SetPixelSizes(data, std::size_t(text->Data() - program.File().Data()), text->Size());
    }
    WriteOriginal(styles / (prefix + ".msstyles"), data);
    return made;
}

}
