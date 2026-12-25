// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

#include <functional>

class QWidget;

namespace Vitre::Power {

enum class Action { ShutDown, Restart, StandBy, Hibernate };

// Whether systemd runs this computer. Its loginctl can't turn it off, but that
// of elogind, which others use, can.
bool HasSystemd();

// The program to run with its arguments. Empty if there is none.
QStringList CommandFor(Action, bool hasSystemd = HasSystemd());

// Asks the system, as it takes enough space on the disk. False on others than
// those with logind.
bool CanHibernate();

// Does it, and shows what the system said if it refuses, for example because
// someone else is logged on.
void Do(Action, QWidget* parent = nullptr, std::function<void()> const& refused = {});

}
