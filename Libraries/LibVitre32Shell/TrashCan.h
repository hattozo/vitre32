// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace Vitre32::TrashCan {

// What QFile::moveToTrash() and other desktops threw away. See the
// freedesktop.org trash specification.
struct Item {
    QString path;     // where it is now
    QString original; // where it was; empty if nobody knows
    QDateTime deleted;
};

QString HomeDirectory(); // of the files thrown away on the same disk as the home directory
QStringList Directories(); // of all disks
QList<Item> Items();
int Count();

// Both return why it failed, or nothing.
QString Restore(Item const&);
QString Delete(Item const&);

}
