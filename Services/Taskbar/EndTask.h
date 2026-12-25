// SPDX-License-Identifier: BSD-2-Clause
#pragma once

namespace Vitre {

class ShellWindow;

// Asks the program to close the window, and if that has no effect, asks the user
// whether to end it at once.
void EndTask(ShellWindow&);

}
