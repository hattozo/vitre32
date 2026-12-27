// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <string>

// The virtual consoles of Linux (Ctrl+Alt+F1 and so on)
namespace Vitre::Logon::Console {

int Active();               // 0 if there is none
bool Activate(int console); // and waits until it is in front
int FindFree();             // from 8 on, as those before are for people; 0 if there is none
void ShowText(int console); // for a compositor that has not cleaned up
void Release(int console);  // the kernel can forget it
// Makes it the terminal of this process, which must be the first of its session.
bool Enter(int console);

}
