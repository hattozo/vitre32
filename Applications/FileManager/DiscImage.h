// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFileInfo>
#include <QStringList>

class QWidget;

namespace Vitre {

// Shows an .iso file as a disk, with udisks. An administrator has to allow the
// first half of that, making a device from a file, so it asks for the password.
// Ending it needs none, as the disk belongs to the user.
namespace DiscImage {

bool IsImage(QFileInfo const&);
bool CanMount(); // is udisks there?
// Returns where it is then, or nothing. Shows what went wrong.
QString Mount(QFileInfo const&, QWidget* parent);
// What runs as root; for tests.
QStringList MountCommand(QString const& image, QString const& user);

// Of a disk image, a stick or the like, and not of the system.
bool CanUnmount(QString const& path);
bool Unmount(QString const& path, QWidget* parent);

}

}
