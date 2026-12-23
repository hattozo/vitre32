// SPDX-License-Identifier: BSD-2-Clause
#include "QtTheme.h"

#include "QtCanvas.h"

#include <LibSereneCore/XdgPaths.h>

#include <algorithm>

namespace Serene {

using R = ColorRole;

QPalette MakePalette(Theme const& theme)
{
    QPalette palette;
    auto const set = [&](QPalette::ColorRole role, ColorRole color) { palette.setColor(role, ToQColor(theme[color])); };
    set(QPalette::Window, R::Window);
    set(QPalette::WindowText, R::WindowText);
    set(QPalette::Base, R::Base);
    set(QPalette::Text, R::BaseText);
    set(QPalette::Button, R::Button);
    set(QPalette::ButtonText, R::ButtonText);
    set(QPalette::BrightText, R::ThreedHighlight);
    set(QPalette::Light, R::ThreedHighlight);
    set(QPalette::Midlight, R::HoverHighlight);
    set(QPalette::Mid, R::ThreedShadow1);
    set(QPalette::Dark, R::ThreedShadow1);
    set(QPalette::Shadow, R::ThreedShadow2);
    set(QPalette::Highlight, R::Selection);
    set(QPalette::HighlightedText, R::SelectionText);
    set(QPalette::Link, R::Link);
    set(QPalette::LinkVisited, R::VisitedLink);
    set(QPalette::ToolTipBase, R::Tooltip);
    set(QPalette::ToolTipText, R::TooltipText);
    set(QPalette::PlaceholderText, R::PlaceholderText);
    set(QPalette::Accent, R::Accent);

    // Alternate rows lean slightly toward the window color.
    palette.setColor(QPalette::AlternateBase, ToQColor(theme[R::Base].MixedWith(theme[R::Window], 0.3f)));

    palette.setColor(QPalette::Inactive, QPalette::Highlight, ToQColor(theme[R::InactiveSelection]));
    palette.setColor(QPalette::Inactive, QPalette::HighlightedText, ToQColor(theme[R::InactiveSelectionText]));

    for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
        palette.setColor(QPalette::Disabled, role, ToQColor(theme[R::DisabledTextFront]));
    palette.setColor(QPalette::Disabled, QPalette::Light, ToQColor(theme[R::DisabledTextBack]));
    palette.setColor(QPalette::Disabled, QPalette::Base, ToQColor(theme[R::Window]));
    palette.setColor(QPalette::Disabled, QPalette::Highlight, ToQColor(theme[R::InactiveSelection]));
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

QPalette MakeToolTipPalette(Theme const& theme) { return WithSurface(theme, R::Tooltip, R::TooltipText); }
QPalette MakeMenuPalette(Theme const& theme) { return WithSurface(theme, R::MenuBase, R::MenuBaseText); }

QFont LoadFont(FontKind kind)
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const fixed = kind == FontKind::Fixed;
    auto const family = settings.Get("Fonts", fixed ? "FixedFamily" : "Family").value_or(fixed ? "Monospace" : "Sans Serif");
    int const size = settings.GetInt("Fonts", fixed ? "FixedSize" : "Size").value_or(10);

    QFont font(QString::fromStdString(family), std::clamp(size, 4, 72));
    font.setStyleHint(fixed ? QFont::Monospace : QFont::SansSerif);
    font.setHintingPreference(QFont::PreferFullHinting);
    font.setBold(kind == FontKind::Title);
    if (settings.GetBool("Fonts", "Antialias") == false)
        font.setStyleStrategy(QFont::NoAntialias);
    return font;
}

}
