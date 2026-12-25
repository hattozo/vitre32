// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

namespace Vitre {

class Launcher;

void ShowAboutDialog();
void ShowRunDialog(Launcher&);
// The same as typing it there
void RunText(Launcher&, QString const&);

}
