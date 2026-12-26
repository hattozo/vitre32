// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "StylePainter.h"

namespace Vitre {

// What lies on the glass around a window in Windows Vista. The glass itself, with
// what shines through, the tint and the stripes, is made by the compositor.
//
// All measures are those of the original. `frame` is the window with its border;
// that of a maximized window is beyond the screen.
namespace GlassFrame {

// How far the shadow reaches, and the light of a button under the pointer.
static constexpr int ShadowLeft = 14, ShadowTop = 14, ShadowRight = 20, ShadowBottom = 20;
static constexpr int CornerRadius = 8;
static constexpr int LightSide = 9, LightTop = 8, LightHeight = 33;
// How much the reflections of the whole screen move with the window, compared to
// its distance from the middle
static constexpr double Parallax = 0.1153;

struct Tint {
    Color color;
    double opacity; // 1 lets nothing through, as for maximized windows
    double stripes; // of the picture "dwmwindow.reflections"
    // Since Windows 7: how much more of the color there is where it is light behind the
    // glass, and how much of what is behind it can be seen, if that isn't the rest
    double glow { 0 };
    double behind { -1 };
};
Tint TintOf(Theme const&, WindowState, bool maximized);
// That of the taskbar, the start menu and the like
Tint ShellTintOf(Theme const&);

void DrawShadow(Canvas&, Rect const& frame, Theme const&, WindowState);
// The outline and the light in the corners. The place of the content stays empty.
// It begins `extended` pixels lower if the glass goes on into the window, as in
// Explorer, which draws that part with the same function.
void DrawBorder(Canvas&, Rect const& frame, Theme const&, WindowState, bool maximized, int extended = 0, int extendedBelow = 0);
// Only the outline, for a sheet of glass with nothing in it
void DrawOutline(Canvas&, Rect const& sheet, Theme const&);
// The border of a small window without a title, such as those of the tray. It is
// `border` wide, up to that of other windows.
void DrawPane(Canvas&, Rect const& frame, Theme const&, WindowState, int border);
// Behind the title, or nobody could read it on what shines through.
void DrawTitleLight(Canvas&, Rect const& text, Theme const&, WindowState);

enum class ButtonState { Normal, Hovered, Pressed, Disabled };
enum class ButtonPlace { Left, Middle, Right, Alone };
void DrawButton(Canvas&, Rect const&, Theme const&, PixelGlyph, ButtonPlace, ButtonState, WindowState);
// Goes beyond the frame.
void DrawButtonLight(Canvas&, Rect const& button, Theme const&, PixelGlyph, ButtonPlace, double strength);

}

}
