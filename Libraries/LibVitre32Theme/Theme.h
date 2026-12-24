// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Color.h"

#include <LibVitre32Core/ConfigFile.h>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Vitre32 {

// The names are those of SerenityOS, so its theme files load unchanged.
#define VITRE32_ENUMERATE_COLOR_ROLES(C)                                                        \
    C(Accent) C(ActiveLink)                                                                    \
    C(ActiveWindowBorder1) C(ActiveWindowBorder2) C(ActiveWindowTitle)                         \
    C(ActiveWindowTitleShadow) C(ActiveWindowTitleStripes)                                     \
    C(Base) C(BaseText) C(Button) C(ButtonText)                                                \
    C(DesktopBackground) C(DisabledTextBack) C(DisabledTextFront) C(FocusOutline)              \
    C(HighlightWindowBorder1) C(HighlightWindowBorder2) C(HighlightWindowTitle)                \
    C(HighlightWindowTitleShadow) C(HighlightWindowTitleStripes)                               \
    C(HoverHighlight) C(InactiveSelection) C(InactiveSelectionText)                            \
    C(InactiveWindowBorder1) C(InactiveWindowBorder2) C(InactiveWindowTitle)                   \
    C(InactiveWindowTitleShadow) C(InactiveWindowTitleStripes)                                 \
    C(Link) C(MenuBase) C(MenuBaseText) C(MenuSelection) C(MenuSelectionText) C(MenuStripe)    \
    C(MovingWindowBorder1) C(MovingWindowBorder2) C(MovingWindowTitle)                         \
    C(MovingWindowTitleShadow) C(MovingWindowTitleStripes)                                     \
    C(OverlayBackground) C(OverlayText) C(PlaceholderText)                                     \
    C(RubberBandBorder) C(RubberBandFill) C(Selection) C(SelectionText)                         \
    C(SyntaxComment) C(SyntaxControlKeyword) C(SyntaxFunction) C(SyntaxNumber)                 \
    C(SyntaxOperator) C(SyntaxPreprocessorStatement) C(SyntaxPreprocessorValue) C(TextCursor)  \
    C(ThreedHighlight) C(ThreedShadow1) C(ThreedShadow2)                                       \
    C(Tooltip) C(TooltipText) C(Tray) C(TrayText) C(VisitedLink) C(Window) C(WindowText)

#define VITRE32_ENUMERATE_METRIC_ROLES(C) \
    C(BorderThickness) C(TitleHeight) C(TitleButtonWidth) C(TitleButtonHeight)

#define VITRE32_ENUMERATE_FLAG_ROLES(C) C(IsDark)

#define VITRE32_ROLE(name) name,
enum class ColorRole { VITRE32_ENUMERATE_COLOR_ROLES(VITRE32_ROLE) Count };
enum class MetricRole { VITRE32_ENUMERATE_METRIC_ROLES(VITRE32_ROLE) Count };
enum class FlagRole { VITRE32_ENUMERATE_FLAG_ROLES(VITRE32_ROLE) Count };
#undef VITRE32_ROLE

std::string_view ToString(ColorRole);
std::string_view ToString(MetricRole);
std::string_view ToString(FlagRole);

class Theme {
public:
    // The built-in default theme.
    Theme();

    // Invalid or missing entries keep their default value. Missing titlebar
    // stripes and shadows are transparent instead, as many themes omit them.
    static Theme FromConfig(ConfigFile const&);
    static std::optional<Theme> Load(std::filesystem::path const&);

    // The theme the user chose: $VITRE32_THEME, else [Theme] Name in the
    // settings file, else Default. Both take a theme name or an absolute path.
    static std::filesystem::path ActivePath();

    // Writes this theme's values into a file, leaving its other entries alone.
    void WriteTo(ConfigFile&) const;

    std::string const& Name() const { return m_name; }
    void SetName(std::string name) { m_name = std::move(name); }

    Color operator[](ColorRole role) const { return m_colors[std::size_t(role)]; }
    int operator[](MetricRole role) const { return m_metrics[std::size_t(role)]; }
    bool operator[](FlagRole role) const { return m_flags[std::size_t(role)]; }

    // Whether windows show their geometry in a translucent frame while they are
    // moved. Vitre32 has only the one image, whatever path the theme gives.
    bool HasOverlayFrame() const { return m_hasOverlayFrame; }

    // The name of the terminal colors that go with it, from ColorSchemes/.
    std::string const& ColorScheme() const { return m_colorScheme; }

    void Set(ColorRole role, Color value) { m_colors[std::size_t(role)] = value; }
    void Set(MetricRole, int value);
    void Set(FlagRole role, bool value) { m_flags[std::size_t(role)] = value; }

    bool operator==(Theme const&) const = default;

private:
    struct Uninitialized { };
    explicit Theme(Uninitialized) { }
    static Theme const& BuiltIn();
    void Apply(ConfigFile const&);

    std::string m_name;
    std::array<Color, std::size_t(ColorRole::Count)> m_colors {};
    std::array<int, std::size_t(MetricRole::Count)> m_metrics {};
    std::array<bool, std::size_t(FlagRole::Count)> m_flags {};
    bool m_hasOverlayFrame { false };
    std::string m_colorScheme { "Default" };
};

}
