// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

namespace Vitre {

// The names of the tablets that are plugged in, as far as the system tells. A driver such
// as OpenTabletDriver makes one of its own.
QStringList FindTablets();

// Whether OpenTabletDriver runs in one of its modes that only move a mouse, as it does by
// default ("Absolute Mode"). Nothing hears of the pressure of the pen then.
bool IsPenOnlyMouse();

}
