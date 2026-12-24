// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

namespace Vitre32::MediaFiles {

QString FormatTime(qint64 milliseconds); // 01:23 or 1:02:03

// The files in a playlist (M3U), with whole paths.
QStringList ReadPlaylist(QString const& path);
bool IsPlaylist(QString const& path);

// Kept in the settings under the program's name.
int LoadVolume(char const* program); // percent
void SaveVolume(char const* program, int percent);

}
