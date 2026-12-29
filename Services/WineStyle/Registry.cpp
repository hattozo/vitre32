// SPDX-License-Identifier: BSD-2-Clause
#include "Registry.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <format>

namespace Vitre::Wine {

static constexpr char const* s_colors = "HKEY_CURRENT_USER\\Control Panel\\Colors";
static constexpr char const* s_desktop = "HKEY_CURRENT_USER\\Control Panel\\Desktop";
static constexpr char const* s_metrics = "HKEY_CURRENT_USER\\Control Panel\\Desktop\\WindowMetrics";
static constexpr char const* s_theme = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager";
static constexpr char const* s_fonts = "HKEY_CURRENT_USER\\Software\\Wine\\Fonts";

static std::string Lower(std::string_view text)
{
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    return lower;
}

static std::string Quoted(std::string_view text)
{
    std::string quoted = "\"";
    for (char const c : text) {
        if (c == '"' || c == '\\')
            quoted += '\\';
        if (c != '\n' && c != '\r')
            quoted += c;
    }
    return quoted + '"';
}

// A LOGFONTW.
static std::string FontData(ThemeFont const& font)
{
    std::vector<unsigned> bytes;
    auto const number = [&](std::uint32_t value, int size) {
        for (int i = 0; i < size; ++i)
            bytes.push_back(value >> 8 * i & 255);
    };
    number(std::uint32_t(-font.pixels), 4);
    for (int i = 0; i < 3; ++i)
        number(0, 4); // width and angles
    number(font.bold ? 700 : 400, 4);
    number(font.italic, 1);
    for (int i = 0; i < 7; ++i)
        number(0, 1);
    // Families are ASCII here; others would need converting.
    for (std::size_t i = 0; i < 32; ++i) {
        auto const c = i < 31 && i < font.family.size() ? static_cast<unsigned char>(font.family[i]) : 0;
        number(c < 128 ? c : '?', 2);
    }
    std::string text = "hex:";
    for (std::size_t i = 0; i < bytes.size(); ++i)
        text += std::format("{}{:02x}", i ? "," : "", bytes[i]);
    return text;
}

std::vector<RegistryValue> ValuesFor(Theme const& theme, std::filesystem::path const& fonts, bool smoothFonts)
{
    std::vector<RegistryValue> values;
    for (int i = 0; i < int(ColorRole::Count); ++i) {
        auto const color = theme[ColorRole(i)];
        values.push_back({ s_colors, std::string(ToString(ColorRole(i))), std::format("\"{} {} {}\"", color.r, color.g, color.b) });
    }
    // Windows would draw selected menu items in these colors without a style.
    auto const hilight = theme[ColorRole::Hilight];
    auto const menu = theme[ColorRole::Menu];
    values.push_back({ s_colors, "MenuHilight", std::format("\"{} {} {}\"", hilight.r, hilight.g, hilight.b) });
    values.push_back({ s_colors, "MenuBar", std::format("\"{} {} {}\"", menu.r, menu.g, menu.b) });

    for (auto const role : { MetricRole::BorderWidth, MetricRole::ScrollWidth, MetricRole::ScrollHeight, MetricRole::CaptionWidth, MetricRole::CaptionHeight,
             MetricRole::SmCaptionWidth, MetricRole::SmCaptionHeight, MetricRole::MenuWidth, MetricRole::MenuHeight }) {
        // In twentieths of a point, as negative numbers.
        values.push_back({ s_metrics, std::string(ToString(role)), std::format("\"{}\"", -15 * theme[role]) });
    }
    values.push_back({ s_metrics, "PaddedBorderWidth", "\"0\"" });
    for (int i = 0; i < int(FontRole::Count); ++i) {
        auto font = theme[FontRole(i)];
        auto other = FontForLanguage(font.family, font.pixels);
        font.family = std::move(other.family);
        font.pixels = other.pixels;
        values.push_back({ s_metrics, std::string(ToString(FontRole(i))) + "Font", FontData(font) });
    }

    // Otherwise Wine smooths fonts as the user wants them on other desktops.
    values.push_back({ s_desktop, "FontSmoothing", smoothFonts ? "\"2\"" : "\"0\"" });
    values.push_back({ s_desktop, "FontSmoothingType", smoothFonts ? "dword:00000002" : "dword:00000000" });

    // Without a visual style, so that the colors count.
    values.push_back({ s_theme, "ThemeActive", "\"0\"" });
    for (auto const* name : { "DllName", "ColorName", "SizeName", "LoadedBefore" })
        values.push_back({ s_theme, name, {} });

    // The imported fonts are otherwise only known to this desktop's programs.
    values.push_back({ s_fonts, "Path", fonts.empty() ? std::string() : Quoted(fonts.string()) });
    return values;
}

// Works whatever drives the user has set up.
static std::string WindowsPath(std::filesystem::path const& path) { return "\\\\?\\unix" + path.string(); }

std::vector<RegistryValue> StyleValues(std::filesystem::path const& path)
{
    auto const scheme = ConfigFile::Load(path);
    auto const get = [&](char const* key) { return scheme ? scheme->Get("Style", key).value_or("") : std::string(); };
    auto const name = get("File");
    auto const file = name.empty() || name.find('/') != std::string::npos ? std::nullopt : XdgPaths::FindResource("Styles/" + name);
    if (!file)
        return {};
    return { { s_theme, "ThemeActive", "\"1\"" }, { s_theme, "DllName", Quoted(WindowsPath(*file)) }, { s_theme, "ColorName", Quoted(get("ColorName")) }, { s_theme, "SizeName", Quoted(get("SizeName")) }, { s_theme, "LoadedBefore", "\"1\"" } };
}

std::vector<RegistryValue> IconValues(std::filesystem::path const& directory)
{
    static constexpr struct {
        char const* type;
        char const* program;
        int icon;
        int newer { 0 }; // in imageres.dll, which Windows has since Vista
    } s_icons[] = {
        { "Folder", "shell32.dll", 4, 3 },
        { "Directory", "shell32.dll", 4, 3 },
        { "Drive", "shell32.dll", 9 },
        { "Unknown", "shell32.dll", 1, 2 },
        { "txtfile", "shell32.dll", 152, 102 },
        { "inifile", "shell32.dll", 151, 69 },
        { "batfile", "shell32.dll", 153, 68 },
        { "cmdfile", "shell32.dll", 153, 68 },
        { "dllfile", "shell32.dll", 154, 67 },
        { "CLSID\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "shell32.dll", 16 }, // My Computer
        { "CLSID\\{208D2C60-3AEA-1069-A2D7-08002B30309D}", "shell32.dll", 18 }, // My Network Places
        { "CLSID\\{645FF040-5081-101B-9F08-00AA002F954E}", "shell32.dll", 32 }, // Recycle Bin
        { "CLSID\\{21EC2020-3AEA-1069-A2DD-08002B30309D}", "shell32.dll", 137 }, // Control Panel
        { "CLSID\\{9D20AAE8-0625-44B0-9CA7-71889C2254D9}", "shell32.dll", 9 }, // the root of Unix
        { "CLSID\\{450D8FBA-AD25-11D0-98A8-0800361B1103}", "mydocs.dll", 100 }, // My Documents
    };
    std::vector<RegistryValue> values;
    for (auto const& icon : s_icons) {
        std::error_code ec;
        auto program = directory / icon.program;
        auto number = icon.icon;
        if (auto const newer = directory / "imageres.dll"; icon.newer && std::filesystem::is_regular_file(newer, ec)) {
            program = newer;
            number = icon.newer;
        }
        if (std::filesystem::is_regular_file(program, ec))
            values.push_back({ std::string("HKEY_LOCAL_MACHINE\\Software\\Classes\\") + icon.type + "\\DefaultIcon", "", Quoted(std::format("{},-{}", WindowsPath(program), number)) });
    }
    return values;
}

std::vector<RegistryValue> SoundValues(std::function<std::filesystem::path(std::string const& event)> const& find)
{
    // By the program that has them and by the name that Windows gives the event
    static constexpr struct {
        char const* program;
        char const* name;
        char const* event;
    } s_sounds[] = {
        { ".Default", ".Default", "SystemDefault" },
        { ".Default", "SystemDefault", "SystemDefault" }, // as Wine calls it
        { ".Default", "SystemAsterisk", "SystemAsterisk" },
        { ".Default", "SystemExclamation", "SystemExclamation" },
        { ".Default", "SystemHand", "SystemHand" },
        { ".Default", "SystemQuestion", "SystemQuestion" },
        { ".Default", "MailBeep", "MailBeep" },
        { ".Default", "AppGPFault", "AppGPFault" },
        { "Explorer", "EmptyRecycleBin", "EmptyRecycleBin" },
        { "Explorer", "Navigating", "Navigating" },
    };
    std::vector<RegistryValue> values;
    for (auto const& sound : s_sounds) {
        auto const file = find(sound.event);
        values.push_back({ std::format("HKEY_CURRENT_USER\\AppEvents\\Schemes\\Apps\\{}\\{}\\.Current", sound.program, sound.name), "", Quoted(file.empty() ? std::string() : WindowsPath(file)) });
    }
    return values;
}

std::map<std::pair<std::string, std::string>, std::string> ParseExport(std::string_view text)
{
    std::map<std::pair<std::string, std::string>, std::string> values;
    std::string key;
    std::string line;
    while (!text.empty()) {
        auto const end = text.find('\n');
        auto part = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view {} : text.substr(end + 1);
        while (part.ends_with('\r'))
            part.remove_suffix(1);
        if (!line.empty())
            part.remove_prefix(std::min(part.find_first_not_of(' '), part.size()));
        line += part;
        // Only binary data goes on in the next line.
        if (line.ends_with('\\') && line.find("=hex") != std::string::npos) {
            line.pop_back();
            continue;
        }
        if (line.starts_with('[') && line.ends_with(']')) {
            key = Lower(std::string_view(line).substr(1, line.size() - 2));
        } else if (line.starts_with("@=")) {
            values[{ key, "" }] = line.substr(2);
        } else if (line.starts_with('"')) {
            std::string name;
            std::size_t i = 1;
            for (; i < line.size() && line[i] != '"'; ++i) {
                if (line[i] == '\\' && i + 1 < line.size())
                    ++i;
                name += line[i];
            }
            if (i + 1 < line.size() && line[i + 1] == '=')
                values[{ key, Lower(name) }] = line.substr(i + 2);
        }
        line.clear();
    }
    return values;
}

std::string ToUtf16(std::string_view text)
{
    std::string wide = "\xff\xfe";
    auto const put = [&](std::uint32_t unit) {
        wide += char(unit & 255);
        wide += char(unit >> 8);
    };
    for (std::size_t i = 0; i < text.size();) {
        auto const first = static_cast<unsigned char>(text[i++]);
        int const more = first < 0xc0 ? 0 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        std::uint32_t c = more == 0 ? first : first & (0x3f >> more);
        for (int n = 0; n < more && i < text.size(); ++n)
            c = c << 6 | (static_cast<unsigned char>(text[i++]) & 0x3f);
        if (c < 0x10000) {
            put(c);
        } else {
            put(0xd800 + ((c - 0x10000) >> 10 & 0x3ff));
            put(0xdc00 + (c & 0x3ff));
        }
    }
    return wide;
}

std::string FromUtf16(std::string_view wide)
{
    if (!wide.starts_with("\xff\xfe"))
        return std::string(wide);
    std::string text;
    auto const unit = [&](std::size_t i) { return std::uint32_t(static_cast<unsigned char>(wide[i]) | static_cast<unsigned char>(wide[i + 1]) << 8); };
    for (std::size_t i = 2; i + 1 < wide.size(); i += 2) {
        auto c = unit(i);
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < wide.size()) {
            i += 2;
            c = 0x10000 + ((c - 0xd800) << 10) + (unit(i) - 0xdc00);
        }
        if (c < 0x80) {
            text += char(c);
            continue;
        }
        int const more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        text += char((0xff00 >> (more + 1) & 0xff) | (c >> 6 * more));
        for (int n = more - 1; n >= 0; --n)
            text += char(0x80 | (c >> 6 * n & 0x3f));
    }
    return text;
}

std::string ToRegFile(std::vector<RegistryValue> const& values)
{
    std::string text = "Windows Registry Editor Version 5.00\r\n";
    std::string key;
    for (auto const& value : values) {
        if (value.key != key)
            text += "\r\n[" + value.key + "]\r\n";
        key = value.key;
        text += (value.name.empty() ? "@" : Quoted(value.name)) + '=' + (value.data.empty() ? "-" : value.data) + "\r\n";
    }
    return text;
}

}
