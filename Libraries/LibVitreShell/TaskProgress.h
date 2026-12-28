// SPDX-License-Identifier: BSD-2-Clause
#pragma once

class QProgressBar;

namespace Vitre {

// Shows how far this program is on its button in the taskbar of Windows 7, by the signal that
// Unity had for its launcher and that other desktops know, too. The state is ours.
namespace TaskProgress {

enum class State { Normal, Paused, Error, Unknown }; // green, yellow, red, and a light that wanders

void Set(double part, State = State::Normal);
void Clear();
// Whatever this bar shows, for as long as it can be seen
void Follow(QProgressBar&);

}

}
