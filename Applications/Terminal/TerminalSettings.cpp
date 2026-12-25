// SPDX-License-Identifier: BSD-2-Clause
#include "TerminalSettings.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtTheme.h>

#include <algorithm>

namespace Vitre {

QFont TerminalSettings::DefaultFont()
{
    auto font = LoadFont(FontKind::Fixed);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.Get("Fonts", "FixedFamily") || !XdgPaths::FindResource("Fonts/terminal.ttf"))
        return font;
    font.setFamily(QStringLiteral("Terminal"));
    font.setPixelSize(12); // its only one
    font.setStyleStrategy(QFont::NoAntialias);
    return font;
}

TerminalSettings TerminalSettings::Load()
{
    TerminalSettings settings;
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const get = [&](char const* key) { return file.Get("Terminal", key).value_or(""); };
    settings.bell = get("Bell") == "Beep" ? Bell::Beep : get("Bell") == "None" ? Bell::None : Bell::Visible;
    settings.confirmClose = file.GetBool("Terminal", "ConfirmClose").value_or(true);
    settings.font = DefaultFont();
    if (auto const family = get("Font"); !family.empty()) {
        settings.customFont = true;
        settings.font.setFamily(QString::fromStdString(family));
        settings.font.setPointSize(std::clamp(file.GetInt("Terminal", "FontSize").value_or(PointSizeOf(settings.font)), 4, 72));
    }
    settings.cursorShape = get("CursorShape") == "Block" ? VT::CursorShape::Block : get("CursorShape") == "Bar" ? VT::CursorShape::Bar : VT::CursorShape::Underline;
    settings.cursorBlink = file.GetBool("Terminal", "CursorBlink").value_or(true);
    settings.historySize = std::clamp(file.GetInt("Terminal", "HistorySize").value_or(1024), 0, 1000000);
    settings.showScrollBar = file.GetBool("Terminal", "ShowScrollBar").value_or(true);
    settings.command = QString::fromStdString(get("Command"));
    return settings;
}

}
