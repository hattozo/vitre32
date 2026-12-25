// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QStringList>

namespace Vitre {

// A program in the start menu of Wine's Windows. They are read from there, as
// what Wine exports for other desktops gets lost easily.
struct WineProgram {
    QString name;
    QString description;
    QStringList folders; // below "Programs", such as "Image-Line"
    QString prefix;
    QString link;   // the .lnk file
    QString target; // empty if it wasn't found
    QString icon;   // a file with an icon, or empty

    QIcon Icon() const;
    void Start() const;
};

// Sorted by folder and name, with the folders first.
QList<WineProgram> WinePrograms();
// All directories that they are in.
QStringList WineProgramDirs();

}
