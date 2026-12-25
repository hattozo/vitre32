// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

namespace Vitre {

// Which programs the user starts most, for the start menu of Windows XP and later.
// It is in Usage.ini, beside the settings, and nobody else gets to know it.
void CountUse(QString const& id); // of a .desktop file
void ForgetUse(QString const& id);
QStringList MostUsed(); // the first one most

}
