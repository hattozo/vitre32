// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QIcon>
#include <QList>
#include <QString>

namespace Vitre {

// The icons on the desktop that are no files, such as My Computer. As in Windows, each can
// be taken away, be renamed and have another picture: [DesktopIcons] has Computer=false,
// ComputerName and ComputerIcon, and so on.
struct DesktopIcon {
    enum class Kind { Documents, Computer, Home, ControlPanel, Trash };
    Kind kind;
    char const* id;
    bool isShown;
    QString name;
    QString usualName;
    QString place; // for Explorer

    static QList<DesktopIcon> All(ConfigFile const&);
    // The Recycle Bin has two, of which the other one is TrashFull.
    static QIcon Picture(ConfigFile const&, Kind, bool isFull = false);
    static char const* PictureKey(Kind, bool isFull = false);
    static QIcon UsualPicture(Kind, bool isFull = false);
};

}
