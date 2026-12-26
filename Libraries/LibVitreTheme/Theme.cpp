// SPDX-License-Identifier: BSD-2-Clause
#include "Theme.h"

#include "DefaultTheme.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace Vitre {

#define VITRE_NAME(name) #name,
static constexpr std::string_view s_colorNames[] = { VITRE_ENUMERATE_COLOR_ROLES(VITRE_NAME) };
static constexpr std::string_view s_metricNames[] = { VITRE_ENUMERATE_METRIC_ROLES(VITRE_NAME) };
static constexpr std::string_view s_fontNames[] = { VITRE_ENUMERATE_FONT_ROLES(VITRE_NAME) };
#undef VITRE_NAME

static constexpr char const* DefaultScheme = "Windows Standard";

std::string_view ToString(ColorRole role) { return s_colorNames[std::size_t(role)]; }
std::string_view ToString(MetricRole role) { return s_metricNames[std::size_t(role)]; }
std::string_view ToString(FontRole role) { return s_fontNames[std::size_t(role)]; }

std::optional<ThemeFont> ThemeFont::Parse(std::string const& text)
{
    std::istringstream stream(text);
    ThemeFont font;
    std::string height, weight, italic;
    if (!std::getline(stream, font.family, ',') || font.family.empty() || !std::getline(stream, height, ',') || !std::getline(stream, weight, ','))
        return {};
    std::getline(stream, italic);
    int const pixels = std::abs(std::atoi(height.c_str()));
    if (pixels == 0)
        return {};
    font.pixels = std::clamp(pixels, 6, 96);
    font.bold = std::atoi(weight.c_str()) >= 600;
    font.italic = std::atoi(italic.c_str()) != 0;
    return font;
}

std::string ThemeFont::ToString() const { return family + ",-" + std::to_string(pixels) + (bold ? ",700," : ",400,") + (italic ? '1' : '0'); }

Theme const& Theme::BuiltIn()
{
    static Theme const theme = [] {
        Theme t { Uninitialized {} };
        t.Apply(ConfigFile::Parse(s_defaultThemeText));
        return t;
    }();
    return theme;
}

Theme::Theme()
    : Theme(BuiltIn())
{
}

Theme Theme::FromConfig(ConfigFile const& file)
{
    Theme theme;
    theme.Apply(file);
    return theme;
}

std::optional<Theme> Theme::Load(std::filesystem::path const& path)
{
    auto const file = ConfigFile::Load(path);
    if (!file)
        return {};
    auto theme = FromConfig(*file);
    if (!file->Get("Theme", "Name"))
        theme.m_name = path.stem().string();
    return theme;
}

// As Windows writes it, with the opacity first: #45409efe
static std::optional<Color> ParseGlassColor(std::string const& text)
{
    auto const color = text.size() == 9 ? Color::Parse("#" + text.substr(3)) : std::nullopt;
    if (!color)
        return {};
    return Color { color->r, color->g, color->b, std::uint8_t(std::strtoul(text.substr(1, 2).c_str(), nullptr, 16)) };
}

std::optional<Theme> Theme::LoadActive()
{
    auto theme = Load(ActivePath());
    if (!theme || !theme->m_hasGlass)
        return theme;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (auto const color = ParseGlassColor(settings.Get("Appearance", "GlassColor").value_or("")))
        theme->m_glassColor = *color;
    theme->m_isGlassOpaque = !settings.GetBool("Appearance", "Transparency").value_or(true);
    return theme;
}

void Theme::Apply(ConfigFile const& file)
{
    m_name = file.Get("Theme", "Name").value_or(m_name);
    m_skinName = file.Get("Style", "Skin").value_or("");
    m_skin = m_skinName.empty() ? nullptr : Skin::Load(m_skinName);
    m_hasGlass = m_skin && m_skin->Has("dwmwindow.topframe") && file.GetBool("Style", "Glass").value_or(false);
    if (auto const color = ParseGlassColor(file.Get("Style", "GlassColor").value_or("")))
        m_glassColor = *color;
    m_paddedBorder = std::clamp(file.GetInt("Metrics", "PaddedBorderWidth").value_or(0), 0, 20);
    for (std::size_t i = 0; i < m_colors.size(); ++i) {
        auto const text = file.Get("Colors", s_colorNames[i]);
        if (!text)
            continue;
        if (auto const color = Color::Parse(*text))
            m_colors[i] = *color;
        else
            Log(LogLevel::Warning, "Theme", std::string(s_colorNames[i]) + ": invalid color '" + *text + "'");
    }
    // Schemes from before Windows 98 have no second color for titlebars.
    for (auto const& [gradient, plain] : { std::pair { ColorRole::GradientActiveTitle, ColorRole::ActiveTitle },
             { ColorRole::GradientInactiveTitle, ColorRole::InactiveTitle } }) {
        if (file.Get("Colors", ToString(plain)) && !file.Get("Colors", ToString(gradient)))
            Set(gradient, (*this)[plain]);
    }
    for (std::size_t i = 0; i < m_metrics.size(); ++i) {
        if (auto const value = file.GetInt("Metrics", s_metricNames[i]))
            Set(MetricRole(i), *value);
    }
    for (std::size_t i = 0; i < m_fonts.size(); ++i) {
        if (auto const text = file.Get("Fonts", s_fontNames[i])) {
            if (auto font = ThemeFont::Parse(*text))
                m_fonts[i] = std::move(*font);
        }
    }
}

bool Theme::IsDark() const
{
    auto const face = (*this)[ColorRole::ButtonFace];
    return face.r * 299 + face.g * 587 + face.b * 114 < 128 * 1000;
}

void Theme::Set(MetricRole role, int value)
{
    // Bounds that keep a broken file from making windows unusable.
    bool const isBorder = role == MetricRole::BorderWidth;
    m_metrics[std::size_t(role)] = std::clamp(value, isBorder ? 1 : 8, isBorder ? 50 : 256);
}

void Theme::WriteTo(ConfigFile& file) const
{
    file.Set("Theme", "Name", m_name);
    if (!m_skinName.empty())
        file.Set("Style", "Skin", m_skinName);
    if (m_hasGlass) {
        static constexpr char const* digits = "0123456789abcdef";
        file.Set("Style", "Glass", "true");
        file.Set("Style", "GlassColor", std::string("#") + digits[m_glassColor.a >> 4] + digits[m_glassColor.a & 15] + Color { m_glassColor.r, m_glassColor.g, m_glassColor.b }.ToString().substr(1));
    }
    if (m_paddedBorder)
        file.Set("Metrics", "PaddedBorderWidth", std::to_string(m_paddedBorder));
    for (std::size_t i = 0; i < m_colors.size(); ++i)
        file.Set("Colors", s_colorNames[i], m_colors[i].ToString());
    for (std::size_t i = 0; i < m_metrics.size(); ++i)
        file.Set("Metrics", s_metricNames[i], std::to_string(m_metrics[i]));
    for (std::size_t i = 0; i < m_fonts.size(); ++i)
        file.Set("Fonts", s_fontNames[i], m_fonts[i].ToString());
}

bool Theme::IsFor(std::string const& edition, std::filesystem::path const& scheme)
{
    return edition != "2000" || ConfigFile::Load(scheme).value_or(ConfigFile {}).Get("Style", "Skin").value_or("").empty();
}

std::filesystem::path Theme::ActivePath()
{
    std::string name;
    bool isForced = false; // by a test
    if (auto const* env = std::getenv("VITRE_SCHEME"); env && *env) {
        name = env;
        isForced = true;
    }
    if (auto const settings = isForced ? std::nullopt : ConfigFile::Load(XdgPaths::SettingsFile()))
        name = settings->Get("Theme", "Scheme").value_or("");

    if (name.starts_with('/'))
        return name;
    if (!name.empty() && name.find('/') == std::string::npos) {
        // Without the ISO of its version, a visual style falls back to 2000, too.
        if (auto path = XdgPaths::FindResource("Schemes/" + name + ".ini"); path && (isForced || IsFor(XdgPaths::Edition(), *path)))
            return *path;
        Log(LogLevel::Warning, "Theme", "no color scheme named '" + name + "', using " + DefaultScheme);
    }
    // That of the version, once its ISO was imported
    for (auto const& [edition, scheme] : { std::pair { "XP", "Windows XP style - Default (blue)" }, std::pair { "Vista", "Windows Aero" }, std::pair { "7", "Windows Aero" } }) {
        if (XdgPaths::Edition() != edition)
            continue;
        if (auto path = XdgPaths::FindResource(std::string("Schemes/") + scheme + ".ini"))
            return *path;
    }
    return XdgPaths::FindResource(std::string("Schemes/") + DefaultScheme + ".ini").value_or(std::filesystem::path {});
}

}
