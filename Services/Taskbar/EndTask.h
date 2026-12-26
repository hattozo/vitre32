// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QString>

namespace Vitre {

class ShellWindow;

// Asks the program to close the window, and if that has no effect, asks the user
// whether to end it at once.
void EndTask(ShellWindow&);
// Its program hangs, and the user wants to close it. `name` is that of the program.
void AskAboutHanging(ShellWindow&, QString const& name, QIcon const&);

}
