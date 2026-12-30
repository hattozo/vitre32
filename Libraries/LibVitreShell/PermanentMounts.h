// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace Vitre {

// Drives that are there from each start of the computer on, as every drive is in Windows.
// They are lines of /etc/fstab, which the script ChangeMounts writes as root.
namespace PermanentMounts {

struct Entry {
    QString place; // empty if there is none
    bool isOfSystem { false }; // which can't start without it
};
// By its device: "/dev/sdb1"
Entry Find(QString const& device);
// The same for a made-up list. `resolve` finds the device of "UUID=..." and the like.
Entry FindIn(QString const& fstab, QString const& device, std::function<QString(QString const& spec)> const& resolve);
// "/mnt/Holiday Pictures", or with another number if that is taken
QString Suggest(QString const& name);

bool IsAvailable();
// Asks whether and where, and does it with the password. `changed` is called if it did.
void Ask(QWidget* parent, QString const& device, QString const& name, std::function<void()> changed);

}

}
