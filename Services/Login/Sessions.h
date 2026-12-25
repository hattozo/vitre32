// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

namespace Vitre {

// A desktop that one can log on to.
struct Session {
    QString id; // "Vitre32.desktop"
    QString name;
    QStringList command;
    QStringList desktops;

    QStringList Environment() const;
};
// From the wayland-sessions directories. Our own comes first.
QList<Session> LoadSessions();

// The people who can log on, by their login names.
QStringList UserNames();

}
