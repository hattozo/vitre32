// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneShell/Launcher.h>

#include <functional>

class QMenu;

namespace Serene {

// Fills the menu for a click on the wallpaper, which is the same on every
// screen. `created` gets the name of a new file on the desktop.
void FillDesktopMenu(QMenu&, Launcher&, std::function<void(QString const&)> created = {});

}
