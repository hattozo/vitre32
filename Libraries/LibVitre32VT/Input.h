// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Terminal.h"

namespace Vitre32::VT {

struct Modifiers {
    bool shift { false };
    bool alt { false };
    bool control { false };
};

enum class Key {
    Up, Down, Right, Left, Home, End,
    Insert, Delete, PageUp, PageDown,
    Backspace, Tab, Enter, Escape,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
};

// What a key press sends to the program, as in xterm.
std::string EncodeKey(Terminal const&, Key, Modifiers);
// A key that types something. Control turns letters into control characters.
std::string EncodeText(std::string_view utf8, Modifiers);

enum class MouseButton { Left, Middle, Right, WheelUp, WheelDown, None };
enum class MouseAction { Press, Release, Move };
// Empty if the program does not want to know. `row` and `column` are on the
// screen, from zero.
std::string EncodeMouse(Terminal const&, MouseButton, MouseAction, int column, int row, Modifiers);

// Text from the clipboard, without anything that could control the terminal.
std::string EncodePaste(Terminal const&, std::string_view utf8);

}
