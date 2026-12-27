// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/Policy.h>

#include <QByteArray>
#include <QString>

// Policies of programs that aren't ours are kept only in the files that these read. So
// what others change there is seen at once, and nothing can ever disagree.
namespace Vitre::PolicyFile {

struct Found {
    Policy::Value value;
    bool isOther { false }; // there is something that the definition doesn't know
    QString shown;          // what that is
};
// Also for those of the desktop, which are in a file of our own
Found Read(Policy::Info const&, Policy::Scope);

struct Change {
    QString path; // to be written
    QByteArray text;
    QString error; // instead: why it can't be
};
// What the file would be. Everything else in it stays.
Change Prepare(Policy::Info const&, Policy::Scope, Policy::Value const&);

// The files to watch
QStringList Files(Policy::Info const&, Policy::Scope);

}
