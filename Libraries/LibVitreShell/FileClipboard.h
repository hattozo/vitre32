// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

class QMimeData;

namespace Vitre {

// Files in the clipboard, understood by the file managers of other desktops, too
namespace FileClipboard {

void Set(QStringList const& files, bool isCut);
QStringList FilesOf(QMimeData const*); // only local ones
bool IsCut(QMimeData const&);

}

// The path of a program of ours, also from within programs of others, which use the file
// dialog. Empty if there is none.
QString OwnProgram(QString const& name);

// Copies or moves files with the windows of Explorer, in a program of its own
bool TransferFiles(QStringList const& files, QString const& directory, bool isMove);

}
