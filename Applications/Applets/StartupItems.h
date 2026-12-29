// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QList>
#include <QString>

// The programs that start with the session (autostart), also those that are turned off
namespace Vitre {

struct StartupItem {
    QString id; // the name of its file
    QString name;
    QString command;
    QString directory;
    bool isOn { false };
    bool wasOn { false };
    QString disabledAt;
};

// `own` has when one was turned off, in [Startup].
QList<StartupItem> ReadStartup(ConfigFile const& own);
// Only in files of the user: one of the system is hidden by a file of the same name.
bool TurnStartup(StartupItem const&, bool isOn);

}
