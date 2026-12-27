// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QList>
#include <QString>

namespace Vitre::AutoPlay {

// What can be put into the computer, and what happens then: [AutoPlay] in the settings,
// where each kind has its name as the key.
enum class Action { Default, Ask, Open, Play, Nothing };

struct Kind {
    char const* key;
    char const* name;
    char const* icon;
    bool canPlay; // with Media Player
};
QList<Kind> const& Kinds(); // AudioDisc, VideoDisc, Disc, BlankDisc and Drive
QString NameOf(Kind const&);

bool IsOn(ConfigFile const&);
// For `Default`, what the version of Windows does: ask, but nothing at all in Windows 2000
Action For(ConfigFile const&, QString const& key);
Action Chosen(ConfigFile const&, QString const& key); // also `Default`
void Set(ConfigFile&, QString const& key, Action);
QString NameOf(Action);

}
