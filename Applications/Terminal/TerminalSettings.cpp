// SPDX-License-Identifier: BSD-2-Clause
#include "TerminalSettings.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtTheme.h>

#include <algorithm>

namespace Vitre32 {

TerminalSettings TerminalSettings::Load()
{
    TerminalSettings settings;
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const get = [&](char const* key) { return file.Get("Terminal", key).value_or(""); };
    settings.bell = get("Bell") == "Beep" ? Bell::Beep : get("Bell") == "None" ? Bell::None : Bell::Visible;
    settings.confirmClose = file.GetBool("Terminal", "ConfirmClose").value_or(true);
    settings.font = LoadFont(FontKind::Fixed);
    if (auto const family = get("Font"); !family.empty()) {
        settings.customFont = true;
        settings.font.setFamily(QString::fromStdString(family));
        settings.font.setPointSize(std::clamp(file.GetInt("Terminal", "FontSize").value_or(settings.font.pointSize()), 4, 72));
    }
    settings.cursorShape = get("CursorShape") == "Underline" ? VT::CursorShape::Underline : get("CursorShape") == "Bar" ? VT::CursorShape::Bar : VT::CursorShape::Block;
    settings.cursorBlink = file.GetBool("Terminal", "CursorBlink").value_or(true);
    settings.historySize = std::clamp(file.GetInt("Terminal", "HistorySize").value_or(1024), 0, 1000000);
    settings.showScrollBar = file.GetBool("Terminal", "ShowScrollBar").value_or(true);
    settings.command = QString::fromStdString(get("Command"));
    return settings;
}

}
