// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "DisksView.h"

namespace Vitre {

// Changes what is on a disk, through udisks, which asks for the password itself. Whatever
// the window believes is checked again right before: that it is the same partition at the
// same place, and that nothing uses it. All that can fail say why, or nothing.
namespace Partitions {

enum class Type { Primary, Extended, Logical };

// What has to be made for a new one, from the first to the last
struct Step {
    Type type { Type::Primary };
    qint64 start { 0 };
    qint64 size { 0 };
    QString code; // what the partition table calls its kind
};

struct Wish {
    Type type { Type::Primary };
    qint64 size { 0 };
    QString fileSystem; // as udisks calls it. Empty: not formatted
    QString label;
    bool isQuick { true };
    bool mounts { true };
};

// Whether the computer needs it: it holds the system or the user's files, or something
// else is within it that is in use.
bool IsNeeded(DiskRegion const&);
bool IsNeeded(PhysicalDisk const&); // any part of it

// Which types can be made there. None if the disk can't have any more.
QList<Type> TypesFor(PhysicalDisk const&, DiskRegion const&);
// How large one can be at most, in whole megabytes
qint64 Largest(PhysicalDisk const&, DiskRegion const&, Type);
// Nothing if it can't be done. All of it lies within the region.
QList<Step> Plan(PhysicalDisk const&, DiskRegion const&, Wish const&);
bool CanInitialize(PhysicalDisk const&); // it is empty and has no partition table

QString Create(PhysicalDisk const&, DiskRegion const&, Wish const&);
// Of a partition that is there, whether or not it is mounted
QString Format(PhysicalDisk const&, DiskRegion const&, Wish const&);
QString Delete(PhysicalDisk const&, DiskRegion const&); // or the extended partition, if there is nothing in it
// By how many bytes one can grow into the space right behind it, or shrink. The second is
// what its files leave, or -1 if that isn't known, as it isn't mounted. None if its file
// system can't do so.
qint64 MostToGrow(PhysicalDisk const&, DiskRegion const&);
qint64 MostToShrink(PhysicalDisk const&, DiskRegion const&);
QString Grow(PhysicalDisk const&, DiskRegion const&, qint64 by);
QString Shrink(PhysicalDisk const&, DiskRegion const&, qint64 by);
QString MarkActive(PhysicalDisk const&, DiskRegion const&, bool isActive);
QString Initialize(PhysicalDisk const&, bool isGpt);

// How long the extended partitions are, which lsblk doesn't know
QHash<QString, qint64> SizesOf(QStringList const& devices);
QStringList FileSystems(); // that this computer can make: "ntfs", "vfat" and so on
QString NameOf(QString const& fileSystem);

}

}
