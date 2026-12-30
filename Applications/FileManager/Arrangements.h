// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreExplorer/GroupedFiles.h>
#include <LibVitreShell/Libraries.h>

namespace Vitre::Arrangements {

struct Entry {
    QString text;
    GroupBy by;
    bool descends { false };
};

// What "Arrange by" offers in a library, as in Windows 7, without what nothing here could
// tell: authors, tags of documents and the length of videos. The first one is by folder.
QList<Entry> Of(Library::Kind);
QString NameOf(Library::Kind, GroupBy);
// What only the file itself knows: tags of music, and those and the stars that programs
// write into pictures. Files can come from anywhere, so nothing in them is trusted.
QString Describe(GroupBy, QString const& path);

}
