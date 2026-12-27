// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace Vitre {

class Launcher;

// The names that programs have in Windows, for the search field of the start menu and for
// Run: "cmd.exe" is the Command Prompt, and "desk.cpl" the properties of the display.
struct ProgramAlias {
    QString name;        // as someone may type it, without ".exe"
    QString id;          // of its .desktop file, if there is one
    QStringList command; // of another program or a page; empty for that of the .desktop file
};

// Those that begin with the text, of which "cmd" and "cmd.exe" are the same. Only programs
// that there are in this version. The ones with just this name come first.
QList<ProgramAlias> FindAliases(Launcher&, QString const& text);

// Runs "cmd /k dir", "C:\Windows\notepad.exe file.txt", "control desk.cpl" and so on. False
// if the text begins with no such name.
bool RunAlias(Launcher&, QString const& text);

// Puts the folders of Unix where Windows has variables, such as %userprofile%. What it
// doesn't know stays as it is.
QString ExpandVariables(QString const& text);

}
