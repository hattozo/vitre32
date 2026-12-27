// SPDX-License-Identifier: BSD-2-Clause
#include "AutoPlay.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>

#include <array>

namespace Vitre::AutoPlay {

static constexpr std::array s_names { "", "Ask", "Open", "Play", "Nothing" };
static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::AutoPlay", text); }

QList<Kind> const& Kinds()
{
    static QList<Kind> const s_kinds {
        { "AudioDisc", QT_TRANSLATE_NOOP("Vitre::AutoPlay", "Audio CD"), "media-optical-audio", true },
        { "VideoDisc", QT_TRANSLATE_NOOP("Vitre::AutoPlay", "DVD movie"), "media-optical-dvd", true },
        { "Disc", QT_TRANSLATE_NOOP("Vitre::AutoPlay", "Software and games"), "media-optical", false },
        { "BlankDisc", QT_TRANSLATE_NOOP("Vitre::AutoPlay", "Blank CD"), "media-optical-recordable", false },
        { "Drive", QT_TRANSLATE_NOOP("Vitre::AutoPlay", "Removable drives and memory cards"), "drive-removable-media", false },
    };
    return s_kinds;
}

QString NameOf(Kind const& kind) { return Tr(kind.name); }

bool IsOn(ConfigFile const& settings) { return settings.GetBool("AutoPlay", "Enabled").value_or(true); }

Action Chosen(ConfigFile const& settings, QString const& key)
{
    auto const name = settings.Get("AutoPlay", key.toStdString()).value_or("");
    for (std::size_t i = 1; i < s_names.size(); ++i) {
        if (name == s_names[i])
            return Action(i);
    }
    return Action::Default;
}

Action For(ConfigFile const& settings, QString const& key)
{
    if (!IsOn(settings))
        return Action::Nothing;
    auto const chosen = Chosen(settings, key);
    if (chosen != Action::Default)
        return chosen;
    return XdgPaths::IsSince("XP") && key != QLatin1String("BlankDisc") ? Action::Ask : Action::Nothing;
}

void Set(ConfigFile& settings, QString const& key, Action action)
{
    if (action == Action::Default)
        settings.Remove("AutoPlay", key.toStdString());
    else
        settings.Set("AutoPlay", key.toStdString(), s_names[std::size_t(action)]);
}

QString NameOf(Action action)
{
    switch (action) {
    case Action::Default:
        return Tr("Choose a default");
    case Action::Ask:
        return Tr("Ask me every time");
    case Action::Open:
        return Tr("Open folder to view files using Windows Explorer");
    case Action::Play:
        return Tr("Play it");
    case Action::Nothing:
        return Tr("Take no action");
    }
    return {};
}

}
