// SPDX-License-Identifier: BSD-2-Clause
#include "QtTheme.h"

#include "QtCanvas.h"
#include "ThemeWatcher.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreFont/FontSettings.h>

namespace Vitre {

using R = ColorRole;

QPalette MakePalette(Theme const& theme)
{
    QPalette palette;
    auto const set = [&](QPalette::ColorRole role, ColorRole color) { palette.setColor(role, ToQColor(theme[color])); };
    set(QPalette::Window, R::ButtonFace);
    set(QPalette::WindowText, R::ButtonText);
    set(QPalette::Base, R::Window);
    set(QPalette::Text, R::WindowText);
    set(QPalette::Button, R::ButtonFace);
    set(QPalette::ButtonText, R::ButtonText);
    set(QPalette::BrightText, R::ButtonHilight);
    set(QPalette::Light, R::ButtonHilight);
    set(QPalette::Midlight, R::ButtonLight);
    set(QPalette::Mid, R::ButtonShadow);
    set(QPalette::Dark, R::ButtonShadow);
    set(QPalette::Shadow, R::ButtonDkShadow);
    set(QPalette::Highlight, R::Hilight);
    set(QPalette::HighlightedText, R::HilightText);
    set(QPalette::Link, R::HotTrackingColor);
    set(QPalette::LinkVisited, R::HotTrackingColor);
    set(QPalette::ToolTipBase, R::InfoWindow);
    set(QPalette::ToolTipText, R::InfoText);
    set(QPalette::PlaceholderText, R::GrayText);
    set(QPalette::Accent, R::Hilight);

    set(QPalette::AlternateBase, R::Window);

    palette.setColor(QPalette::Inactive, QPalette::Highlight, ToQColor(theme[R::ButtonFace]));
    palette.setColor(QPalette::Inactive, QPalette::HighlightedText, ToQColor(theme[R::ButtonText]));

    for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
        palette.setColor(QPalette::Disabled, role, ToQColor(theme[R::GrayText]));
    palette.setColor(QPalette::Disabled, QPalette::Light, ToQColor(theme[R::ButtonHilight]));
    palette.setColor(QPalette::Disabled, QPalette::Base, ToQColor(theme[R::ButtonFace]));
    palette.setColor(QPalette::Disabled, QPalette::Highlight, ToQColor(theme[R::ButtonFace]));
    return palette;
}

static QPalette WithSurface(Theme const& theme, ColorRole background, ColorRole text)
{
    auto palette = MakePalette(theme);
    for (auto role : { QPalette::Window, QPalette::Base, QPalette::Button })
        palette.setColor(role, ToQColor(theme[background]));
    for (auto group : { QPalette::Active, QPalette::Inactive }) {
        for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
            palette.setColor(group, role, ToQColor(theme[text]));
    }
    return palette;
}

QPalette MakeToolTipPalette(Theme const& theme)
{
    auto palette = WithSurface(theme, R::InfoWindow, R::InfoText);
    // Gray in Windows Vista
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("startmiddle::button")) {
        for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText })
            palette.setColor(role, ToQColor(skin->ColorOf("tooltip.standard", "textcolor", theme[R::InfoText])));
    }
    return palette;
}
QPalette MakeMenuPalette(Theme const& theme) { return WithSurface(theme, R::Menu, R::MenuText); }

int PointSizeOf(QFont const& font) { return font.pointSize() > 0 ? font.pointSize() : qRound(font.pixelSize() * 72 / 96.0); }

QFont LoadFont(FontKind kind)
{
    RegisterFonts();
    auto const settings = FontSettings::Load(ThemeWatcher::Instance().Current());
    auto const& wanted = kind == FontKind::Fixed ? settings.fixed
        : kind == FontKind::Title                ? settings.title
        : kind == FontKind::Menu                 ? settings.menu
                                                 : settings.system;
    // Without an ISO, there is no such font for the Terminal.
    bool const smooth = settings.antialias || (kind == FontKind::Fixed && wanted.family == "Lucida Console" && !XdgPaths::FindResource("Fonts/lucon.ttf"));
    QFont font(QString::fromStdString(wanted.family));
    font.setPixelSize(wanted.pixels);
    font.setBold(wanted.bold);
    font.setItalic(wanted.italic);
    bool const isWindows = !smooth || (settings.subpixels && XdgPaths::FindResource("Fonts/segoeui.ttf"));
    font.setKerning(!isWindows); // which Windows does not do
    font.setStyleHint(kind == FontKind::Fixed ? QFont::Monospace : QFont::SansSerif);
    // Windows' fonts are made to be adjusted to the pixels.
    font.setHintingPreference(isWindows ? QFont::PreferFullHinting : QFont::PreferDefaultHinting);
    font.setStyleStrategy(smooth ? QFont::PreferAntialias : QFont::NoAntialias);
    return font;
}

}
