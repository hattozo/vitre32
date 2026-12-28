// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre {

class ConfigFile;
struct DesktopEntry;

// What [Tablet] says about drawing tablets and their pens. The compositor follows it, and
// Tablet Properties and Pen and Input Devices change it.
struct PenSettings {
    enum class Button { RightClick, MiddleClick, LeftClick, DoubleClick, Scroll, Back, Forward, Nothing };
    static constexpr std::array s_buttons { "RightClick", "MiddleClick", "LeftClick", "DoubleClick", "Scroll", "Back", "Forward", "Nothing" };
    enum class Flick { Nothing, ScrollUp, ScrollDown, Back, Forward, Cut, Copy, Paste, Delete, Undo, Redo, Save, Print };
    static constexpr std::array s_flicks { "Nothing", "ScrollUp", "ScrollDown", "Back", "Forward", "Cut", "Copy", "Paste", "Delete", "Undo", "Redo", "Save", "Print" };

    // Which programs get the pen itself, with its pressure. It is a mouse for all others.
    enum class Programs { Drawing, All, None };
    static constexpr std::array s_programs { "Drawing", "All", "None" };
    Programs programs { Programs::Drawing };
    // What the user has chosen for single ones, by NameOf()
    std::vector<std::string> with;
    std::vector<std::string> without;

    Button lower { Button::RightClick };
    Button upper { Button::MiddleClick };
    int tipFeel { s_normalFeel }; // from soft to firm, 0 to 6
    int eraserFeel { s_normalFeel };
    int tilt { 0 };           // 0 to 2
    int doubleClickTime { 500 }; // milliseconds, which it shares with the mouse
    int doubleTapReach { 2 }; // how far apart two taps may be, 0 (off) to 4
    bool steadiesClicks { true }; // the pointer stays in its place until the hand really moves
    bool clickSound { false };
    bool eraserErases { true };

    bool isMouse { false }; // moves the pointer from where it is
    int mouseSpeed { 5 };   // 0 to 10
    std::string screen;     // the name of the one that it reaches, or empty for all
    // The part of the tablet that is used, in percent
    int left { 0 };
    int top { 0 };
    int right { 100 };
    int bottom { 100 };
    bool keepsProportions { false };
    bool isLeftHanded { false }; // the tablet is turned round

    // Of Windows Vista and 7
    bool holdForRightClick { false };
    int holdSpeed { 5 };    // how soon, 0 (short) to 10
    int holdDuration { 5 }; // for how long, 0 to 10
    bool usesFlicks { false };
    bool editsWithFlicks { false }; // diagonally
    int flickPrecision { 1 };       // from relaxed to precise, 0 to 4
    std::array<Flick, 8> flicks { Flick::ScrollUp, Flick::Copy, Flick::Forward, Flick::Paste, Flick::ScrollDown, Flick::Undo, Flick::Back, Flick::Delete }; // clockwise from above
    bool showsTap { false };
    bool showsDoubleTap { false };
    bool showsButton { false };
    bool showsButtonTap { false };
    bool hasPenCursor { false };

    static constexpr int s_normalFeel = 3;

    PenSettings(); // with the defaults of the current version
    static PenSettings From(ConfigFile const&);
    void WriteTo(ConfigFile&) const; // only what is not the default

    // A program by its app id or X11 class: the name of its .desktop file if it has one
    static std::string NameOf(std::vector<DesktopEntry> const&, std::string_view appId);
    // Whether it can do something with a pen, by what kind of program it is
    static bool IsForDrawing(std::vector<DesktopEntry> const&, std::string_view appId);
    bool GetsPen(std::vector<DesktopEntry> const&, std::string_view appId) const;

    // What a program is told for the pressure of the pen, both 0 to 1
    static double Pressure(double pressure, int feel);
    int HoldTime() const { return 300 + holdSpeed * 100; }       // milliseconds
    int HoldDuration() const { return 1000 + holdDuration * 600; } // after that
    double DoubleTapDistance() const { return std::array { 0.0, 0.8, 1.6, 2.6, 4.0 }[std::size_t(doubleTapReach)]; } // millimeters
};

}
