// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QMenu>

#include <functional>

class QAction;

namespace Vitre {

// The menu of a program in the start menu, for all versions: the one that its shortcut has
// in Explorer.
struct ProgramShortcut {
    QString id;     // of a .desktop file, or empty
    QString file;   // that one, or the .lnk of a program in Wine
    QString target; // what a .lnk starts
    QString name;

    bool IsValid() const { return !file.isEmpty(); }
    void KeepIn(QAction&) const;
    static ProgramShortcut Of(QAction const&);
    static ProgramShortcut Of(DesktopEntry const&);
};

// The buttons beside the start menu: Quick Launch, or those of Windows 7. The taskbar says how.
struct ProgramPins {
    static inline std::function<bool(QString const& id)> has;
    static inline std::function<void(QString const& id, bool)> set;
};

struct ProgramMenuOptions {
    bool isPinned { false };             // in the start menu
    std::function<void(bool)> pin;       // there; not offered without
    std::function<void()> removeFromList; // the same
    std::function<void()> open;
    bool isInAllPrograms { false };    // where the shortcut itself can be changed
};
void FillProgramMenu(QMenu&, Launcher&, ProgramShortcut const&, ProgramMenuOptions const&);
// That of a file or folder which was found
void FillFileMenu(QMenu&, Launcher&, QString const& path);

}
