// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

#include <cstdint>

class QKeyEvent;

namespace Vitre32 {

// A key with modifiers. As text it follows the XDG shortcuts specification:
// CTRL+ALT+Insert, with the names of XKB.
struct ShortcutKey {
    enum Modifier : std::uint32_t { Shift = 1, Control = 2, Alt = 4, Super = 8 }; // of vitre32_shell_v1
    std::uint32_t modifiers { 0 };
    std::uint32_t keysym { 0 }; // zero for none

    bool IsValid() const { return keysym != 0; }
    bool IsModifier() const;
    static ShortcutKey Parse(QString const&);
    static ShortcutKey From(QKeyEvent const&);
    QString ToString() const;
    QString ForUser() const; // Ctrl+Alt+Insert
    bool operator==(ShortcutKey const&) const = default;
};

}
