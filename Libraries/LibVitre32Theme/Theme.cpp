// SPDX-License-Identifier: BSD-2-Clause
#include "Theme.h"

#include "DefaultTheme.h"

#include <LibVitre32Core/Log.h>
#include <LibVitre32Core/XdgPaths.h>

#include <algorithm>
#include <cstdlib>

namespace Vitre32 {

#define VITRE32_NAME(name) #name,
static constexpr std::string_view s_colorNames[] = { VITRE32_ENUMERATE_COLOR_ROLES(VITRE32_NAME) };
static constexpr std::string_view s_metricNames[] = { VITRE32_ENUMERATE_METRIC_ROLES(VITRE32_NAME) };
static constexpr std::string_view s_flagNames[] = { VITRE32_ENUMERATE_FLAG_ROLES(VITRE32_NAME) };
#undef VITRE32_NAME

std::string_view ToString(ColorRole role) { return s_colorNames[std::size_t(role)]; }
std::string_view ToString(MetricRole role) { return s_metricNames[std::size_t(role)]; }
std::string_view ToString(FlagRole role) { return s_flagNames[std::size_t(role)]; }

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
    for (auto role : { ColorRole::ActiveWindowTitleShadow, ColorRole::ActiveWindowTitleStripes,
             ColorRole::InactiveWindowTitleShadow, ColorRole::InactiveWindowTitleStripes,
             ColorRole::MovingWindowTitleShadow, ColorRole::MovingWindowTitleStripes,
             ColorRole::HighlightWindowTitleShadow, ColorRole::HighlightWindowTitleStripes })
        theme.Set(role, { 0, 0, 0, 0 });
    theme.Apply(file);
    return theme;
}

std::optional<Theme> Theme::Load(std::filesystem::path const& path)
{
    auto const file = ConfigFile::Load(path);
    if (!file)
        return {};
    auto theme = FromConfig(*file);
    if (!file->Get("Menu", "Name"))
        theme.m_name = path.stem().string();
    return theme;
}

void Theme::Apply(ConfigFile const& file)
{
    if (auto name = file.Get("Menu", "Name")) {
        // '&' marks the menu shortcut letter.
        std::erase(*name, '&');
        m_name = *name;
    }

    for (std::size_t i = 0; i < m_colors.size(); ++i) {
        auto const text = file.Get("Colors", s_colorNames[i]);
        if (!text)
            continue;
        if (auto const color = Color::Parse(*text))
            m_colors[i] = *color;
        else
            Log(LogLevel::Warning, "Theme", std::string(s_colorNames[i]) + ": invalid color '" + *text + "'");
    }
    for (std::size_t i = 0; i < m_metrics.size(); ++i) {
        if (auto const value = file.GetInt("Metrics", s_metricNames[i]))
            Set(MetricRole(i), *value);
    }
    for (std::size_t i = 0; i < m_flags.size(); ++i) {
        if (auto const value = file.GetBool("Flags", s_flagNames[i]))
            m_flags[i] = *value;
    }
    // SerenityOS gives the whole path.
    if (auto const scheme = file.Get("Paths", "ColorScheme"))
        m_colorScheme = std::filesystem::path(*scheme).stem().string();
    m_hasOverlayFrame = !file.Get("Paths", "OverlayRectShadow").value_or("").empty();
}

void Theme::Set(MetricRole role, int value)
{
    // Bounds that keep a broken theme file from making windows unusable.
    m_metrics[std::size_t(role)] = std::clamp(value, role == MetricRole::BorderThickness ? 0 : 8, 128);
}

void Theme::WriteTo(ConfigFile& file) const
{
    auto shown = file.Get("Menu", "Name").value_or("");
    std::erase(shown, '&');
    if (shown != m_name)
        file.Set("Menu", "Name", m_name);
    for (std::size_t i = 0; i < m_colors.size(); ++i)
        file.Set("Colors", s_colorNames[i], m_colors[i].ToString());
    for (std::size_t i = 0; i < m_metrics.size(); ++i)
        file.Set("Metrics", s_metricNames[i], std::to_string(m_metrics[i]));
    for (std::size_t i = 0; i < m_flags.size(); ++i)
        file.Set("Flags", s_flagNames[i], m_flags[i] ? "true" : "false");
    if (std::filesystem::path(file.Get("Paths", "ColorScheme").value_or("Default.ini")).stem().string() != m_colorScheme)
        file.Set("Paths", "ColorScheme", "/res/color-schemes/" + m_colorScheme + ".ini");
    // Any path means the same here, so an existing one can stay.
    if (file.Get("Paths", "OverlayRectShadow").value_or("").empty() == m_hasOverlayFrame)
        file.Set("Paths", "OverlayRectShadow", m_hasOverlayFrame ? "/res/icons/themes/Default/overlay-rect-shadow.png" : "");
}

std::filesystem::path Theme::ActivePath()
{
    std::string name;
    if (auto const* env = std::getenv("VITRE32_THEME"); env && *env)
        name = env;
    else if (auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()))
        name = settings->Get("Theme", "Name").value_or("");

    if (name.starts_with('/'))
        return name;
    if (!name.empty() && name.find('/') == std::string::npos) {
        if (auto path = XdgPaths::FindResource("Themes/" + name + ".ini"))
            return *path;
        Log(LogLevel::Warning, "Theme", "no theme named '" + name + "', using Default");
    }
    return XdgPaths::FindResource("Themes/Default.ini").value_or(std::filesystem::path {});
}

}
