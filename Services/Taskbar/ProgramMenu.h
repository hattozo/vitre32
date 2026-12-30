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
// A place at the right of the start menu, which has the menu of the original there. What
// Vitre32 can't do is missing: network drives, sharing and previous versions.
struct StartPlace {
    enum class Kind { Plain, Home, Folder, Library, Computer, Network, ControlPanel };
    Kind kind { Kind::Plain };
    QString path {}; // of a folder, or the key of a library
};
// `changed` is called when the place has another name.
void FillPlaceMenu(QMenu&, StartPlace const&, std::function<void()> open, std::function<void()> properties, std::function<void()> changed);
// Its name, if the user gave it one
QString NameOfIcon(char const* id, QString const& usual);
// That of a file or folder which was found
void FillFileMenu(QMenu&, Launcher&, QString const& path);

}
