// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"

#include <LibVitreCore/XdgPaths.h>

#include <QAction>
#include <QMenu>

namespace Vitre {

static std::filesystem::path GamesFile() { return XdgPaths::SettingsFile().parent_path() / "Games.ini"; }

ConfigFile LoadGames() { return ConfigFile::Load(GamesFile()).value_or(ConfigFile {}); }

void SaveGames(char const* section, std::initializer_list<std::pair<char const*, std::string>> values)
{
    auto file = LoadGames();
    for (auto const& [key, value] : values)
        file.Set(section, key, value);
    file.Save(GamesFile());
}

QAction* AddAction(QMenu& menu, QString const& text, QKeySequence const& shortcut, QObject* receiver, std::function<void()> const& action)
{
    auto* added = menu.addAction(text);
    added->setShortcut(shortcut);
    QObject::connect(added, &QAction::triggered, receiver, [action] { action(); });
    return added;
}

}
