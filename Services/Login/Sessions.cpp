// SPDX-License-Identifier: BSD-2-Clause
#include "Sessions.h"

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreCore/XdgPaths.h>

#include <QDir>
#include <QLocale>

#include <algorithm>
#include <pwd.h>

namespace Vitre {

QStringList Session::Environment() const
{
    QStringList environment { QStringLiteral("XDG_SESSION_TYPE=wayland") };
    if (!desktops.isEmpty()) {
        environment << QStringLiteral("XDG_CURRENT_DESKTOP=") + desktops.join(QLatin1Char(':'));
        environment << QStringLiteral("XDG_SESSION_DESKTOP=") + desktops.first();
    }
    return environment;
}

QList<Session> LoadSessions()
{
    QList<Session> sessions;
    for (auto const& directory : XdgPaths::DataDirs()) {
        for (auto const& file : QDir(QString::fromStdString((directory / "wayland-sessions").string())).entryInfoList({ QStringLiteral("*.desktop") }, QDir::Files, QDir::Name)) {
            auto const known = std::any_of(sessions.begin(), sessions.end(), [&](auto const& other) { return other.id == file.fileName(); });
            auto const config = ConfigFile::Load(file.filePath().toStdString());
            // `OnlyShowIn` and such are not for sessions.
            if (known || !config || config->GetBool("Desktop Entry", "Hidden").value_or(false) || config->GetBool("Desktop Entry", "NoDisplay").value_or(false))
                continue;
            DesktopEntry entry;
            entry.exec = config->Get("Desktop Entry", "Exec").value_or("");
            Session session;
            for (auto const& word : entry.Command())
                session.command << QString::fromStdString(word);
            if (session.command.isEmpty())
                continue;
            session.id = file.fileName();
            session.name = QString::fromStdString(config->Get("Desktop Entry", "Name[" + QLocale().name().section(QLatin1Char('_'), 0, 0).toStdString() + "]").value_or(config->Get("Desktop Entry", "Name").value_or(session.id.toStdString())));
            session.desktops = QString::fromStdString(config->Get("Desktop Entry", "DesktopNames").value_or("")).split(QLatin1Char(';'), Qt::SkipEmptyParts);
            sessions << session;
        }
    }
    std::stable_partition(sessions.begin(), sessions.end(), [](auto const& session) { return session.id.startsWith(QLatin1String("Vitre32")); });
    return sessions;
}

QStringList UserNames()
{
    QStringList names;
    ::setpwent();
    while (auto const* user = ::getpwent()) {
        auto const shell = QString::fromLocal8Bit(user->pw_shell);
        if (user->pw_uid >= 1000 && user->pw_uid < 60000 && !shell.endsWith(QLatin1String("nologin")) && !shell.endsWith(QLatin1String("/false")))
            names << QString::fromLocal8Bit(user->pw_name);
    }
    ::endpwent();
    names.sort();
    return names;
}

}
