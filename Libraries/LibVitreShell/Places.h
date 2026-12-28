// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QString>

namespace Vitre {

// Places that are no directories.
inline QString const ComputerPlace = QStringLiteral("computer:/");
inline QString const ControlPlace = QStringLiteral("control:/");
inline QString const LibrariesPlace = QStringLiteral("control:/Libraries"); // of Windows 7
inline QString const TrashPlace = QStringLiteral("trash:/");

// A disk or the like, as shown in My Computer.
struct MountedVolume {
    QString path;
    QString name;
    QIcon icon;
    qint64 total { 0 };
    qint64 free { 0 };
    QString type;
};
QList<MountedVolume> Volumes();
// Of a hard disk. Since Windows Vista, the one with the system has the logo of Windows.
QIcon IconOfDisk(QString const& path);
// Drive C: of the user's Wine, which is one of them. Empty without Wine.
QString WineDrive();

// The files that were opened lately in any program, the last one first
QStringList RecentFiles(int most, QList<qint64>* times = nullptr); // in seconds since 1970

// "My Documents" instead of the name of its directory, and so on.
QString NameOfPlace(QString const& path);
QIcon IconOfPlace(QString const& path);
QIcon IconOfLibrary(QString const& path); // of the four in Windows 7

}
