// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Color.h"

#include "Skin.h"

#include <LibVitreCore/ConfigFile.h>

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Vitre {

// Windows' system colors, by their names in the registry.
#define VITRE_ENUMERATE_COLOR_ROLES(C)                                                      \
    C(Scrollbar) C(Background) C(ActiveTitle) C(InactiveTitle) C(Menu) C(Window)              \
    C(WindowFrame) C(MenuText) C(WindowText) C(TitleText) C(ActiveBorder) C(InactiveBorder)   \
    C(AppWorkSpace) C(Hilight) C(HilightText) C(ButtonFace) C(ButtonShadow) C(GrayText)       \
    C(ButtonText) C(InactiveTitleText) C(ButtonHilight) C(ButtonDkShadow) C(ButtonLight)      \
    C(InfoText) C(InfoWindow) C(ButtonAlternateFace) C(HotTrackingColor)                      \
    C(GradientActiveTitle) C(GradientInactiveTitle)

// In pixels, also by their names in the registry.
#define VITRE_ENUMERATE_METRIC_ROLES(C)                                       \
    C(BorderWidth) C(ScrollWidth) C(ScrollHeight) C(CaptionWidth) C(CaptionHeight) \
    C(SmCaptionWidth) C(SmCaptionHeight) C(MenuWidth) C(MenuHeight)             \
    C(IconSpacing) C(IconVerticalSpacing)

#define VITRE_ENUMERATE_FONT_ROLES(C) \
    C(Caption) C(SmCaption) C(Menu) C(Status) C(Message) C(Icon)

#define VITRE_ROLE(name) name,
enum class ColorRole { VITRE_ENUMERATE_COLOR_ROLES(VITRE_ROLE) Count };
enum class MetricRole { VITRE_ENUMERATE_METRIC_ROLES(VITRE_ROLE) Count };
enum class FontRole { VITRE_ENUMERATE_FONT_ROLES(VITRE_ROLE) Count };
#undef VITRE_ROLE

std::string_view ToString(ColorRole);
std::string_view ToString(MetricRole);
std::string_view ToString(FontRole);

struct ThemeFont {
    std::string family;
    int pixels { 11 };
    bool bold { false };
    bool italic { false };

    // Such as "Tahoma,-11,700,0": the name, the height in pixels, the weight
    // and whether it is italic. Windows counts heights without the space above
    // accents as negative.
    static std::optional<ThemeFont> Parse(std::string const&);
    std::string ToString() const;
    bool operator==(ThemeFont const&) const = default;
};

// A color scheme of Windows, from Schemes/. ImportWindows makes these files
// from the user's ISO.
class Theme {
public:
    // Windows Standard, which is compiled in.
    Theme();

    // Invalid or missing entries keep their default value.
    static Theme FromConfig(ConfigFile const&);
    static std::optional<Theme> Load(std::filesystem::path const&);

    // The scheme the user chose: $VITRE_SCHEME, else [Theme] Scheme in the
    // settings file, else Windows Standard. Both take a name or an absolute path.
    static std::filesystem::path ActivePath();
    // That scheme, with the color and transparency of the glass that the user chose:
    // [Appearance] GlassColor and Transparency
    static std::optional<Theme> LoadActive();
    // Windows 2000 offers no visual styles, even if there are some.
    static bool IsFor(std::string const& edition, std::filesystem::path const& scheme);

    // Writes this theme's values into a file, leaving its other entries alone.
    void WriteTo(ConfigFile&) const;

    std::string const& Name() const { return m_name; }
    void SetName(std::string name) { m_name = std::move(name); }

    Color operator[](ColorRole role) const { return m_colors[std::size_t(role)]; }
    int operator[](MetricRole role) const { return m_metrics[std::size_t(role)]; }
    ThemeFont const& operator[](FontRole role) const { return m_fonts[std::size_t(role)]; }
    bool IsDark() const;
    // The pictures that draw it. Null for the classic style
    Skin const* GetSkin() const { return m_skin.get(); }
    std::string const& SkinName() const { return m_skinName; }
    // Whether windows have frames of glass, as in Windows Vista, if the compositor
    // can do that. Its color has the opacity in `a`.
    bool HasGlass() const { return m_hasGlass; }
    Color GlassColor() const { return m_glassColor; }
    // The user wants it opaque, although it has the look of glass.
    bool IsGlassOpaque() const { return m_isGlassOpaque; }
    // The measures of frames in Vista and 7 have this on top of the others.
    int PaddedBorder() const { return m_paddedBorder; }

    void Set(ColorRole role, Color value) { m_colors[std::size_t(role)] = value; }
    void Set(MetricRole, int value);
    void Set(FontRole role, ThemeFont value) { m_fonts[std::size_t(role)] = std::move(value); }

    bool operator==(Theme const&) const = default;

private:
    struct Uninitialized { };
    explicit Theme(Uninitialized) { }
    static Theme const& BuiltIn();
    void Apply(ConfigFile const&);

    std::string m_name;
    std::string m_skinName;
    std::shared_ptr<Skin const> m_skin;
    bool m_hasGlass { false };
    bool m_isGlassOpaque { false };
    Color m_glassColor { 0x40, 0x9e, 0xfe, 0x45 }; // the one of Vista
    int m_paddedBorder { 0 };
    std::array<Color, std::size_t(ColorRole::Count)> m_colors {};
    std::array<int, std::size_t(MetricRole::Count)> m_metrics {};
    std::array<ThemeFont, std::size_t(FontRole::Count)> m_fonts {};
};

}
