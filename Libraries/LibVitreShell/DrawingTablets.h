// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

namespace Vitre {

// The names of the tablets that are plugged in, as far as the system tells. A driver such
// as OpenTabletDriver makes one of its own.
QStringList FindTablets();

}
