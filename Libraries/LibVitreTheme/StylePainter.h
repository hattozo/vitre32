/*
 * Copyright (c) 2018-2023, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2020, Sarah Taube <metalflakecobaltpaint@gmail.com>
 * Copyright (c) 2021-2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2022, Cameron Youell <cameronyouell@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Began as a painter that followed those of SerenityOS. The
 * geometry is now that of DrawEdge() and DrawFrameControl() in Windows 2000.
 */
#pragma once

#include "Canvas.h"
#include "Theme.h"

#include <vector>

namespace Vitre {

enum class FrameStyle {
    Plain,
    RaisedBox,       // EDGE_BUMP
    RaisedContainer, // EDGE_RAISED, as around windows and menus
    RaisedPanel,     // BDR_RAISEDINNER
    SunkenBox,       // EDGE_ETCHED, as around groups
    SunkenContainer, // EDGE_SUNKEN: text boxes and lists
    SunkenPanel,     // BDR_SUNKENOUTER: status bars
};

enum class ButtonStyle {
    Push,    // of dialogs
    Caption, // in titlebars and headers, looking pushed in while pressed
    Task,    // of the taskbar, the same with a bright line at the top while pressed
    Scroll,  // of scrollbars, combo boxes and spin boxes
    Tool,    // flat until hovered
};

struct ButtonState {
    bool enabled { true };
    bool hovered { false };
    bool pressed { false };
    bool checked { false };
    bool isDefault { false }; // reacts to Enter, and has a black outline
};

enum class WindowState { Active, Inactive };

enum class PixelGlyph { Minimize, Maximize, Restore, Close, CheckMark, Bullet };

enum class Arrow { Up, Down, Left, Right };

struct TitleColors {
    Color text;
    Color gradientStart;
    Color gradientEnd;
    Color textShadow { 0, 0, 0, 0 }; // one pixel to the lower right
};

// Where the parts of a decorated window go, relative to the frame's corner.
struct WindowLayout {
    Rect frame;
    Rect titleBar;
    Rect icon; // empty without one
    Rect text;
    std::vector<Rect> buttons; // from right to left: Close, Maximize, Minimize
    Rect content;
};

// Everything whose look depends on the visual style: the classic one is drawn here,
// and others with the pictures of a Skin.
namespace StylePainter {

void DrawFrame(Canvas&, Rect const&, Theme const&, FrameStyle);
void DrawButton(Canvas&, Rect const&, Theme const&, ButtonStyle, ButtonState const&);
enum class Check { No, Yes, Partly };
void DrawCheckBox(Canvas&, Rect const&, Theme const&, Check, ButtonState const&);
// Radio buttons are always 12x12, or 13x13 with a skin.
int RadioButtonSize(Theme const&);
void DrawRadioButton(Canvas&, int x, int y, Theme const&, ButtonState const&);
// A triangle of `rows` rows or columns, 1, 3, 5... pixels wide.
void DrawArrow(Canvas&, Rect const& centeredIn, Arrow, int rows, Color);
// The same on a button, embossed if disabled.
void DrawArrow(Canvas&, Rect const& button, Theme const&, Arrow, int rows, ButtonState const&);
// How large the arrows of a scrollbar are.
inline int ScrollArrowRows(int barWidth) { return barWidth < 16 ? 3 : 4; }
void DrawPixelGlyph(Canvas&, Rect const& centeredIn, PixelGlyph, Color, int scale = 1);
void DrawScrollTrack(Canvas&, Rect const&, Theme const&, bool pressed, bool horizontal = false);
// Tabs above or below a page. `r` is only for this tab, and `edge` the side of
// the page that it ends at.
enum class TabEdge { None, Left, Right };
void DrawTab(Canvas&, Rect const& r, Theme const&, bool below, bool selected = false, bool hovered = false, TabEdge edge = TabEdge::None);
// The bar that is dragged. The arrows are buttons with DrawArrow().
void DrawScrollThumb(Canvas&, Rect const&, Theme const&, bool horizontal, ButtonState const&);
void DrawHeader(Canvas&, Rect const&, Theme const&, ButtonState const&);
// The button of a combo box or a spin box. Half of one for the latter
void DrawDropButton(Canvas&, Rect const&, Theme const&, ButtonState const&);
void DrawSpinButton(Canvas&, Rect const&, Theme const&, bool up, ButtonState const&);
void DrawProgress(Canvas&, Rect const& inside, Theme const&, double progress, bool horizontal, bool fromEnd);
void DrawEtchedLine(Canvas&, Rect const&, Theme const&, bool horizontal);
void DrawToolTip(Canvas&, Rect const&, Theme const&);

// Menus
static constexpr int MenuFrame = 3;
static constexpr int MenuCheckWidth = 20; // the space before texts, with the icon
static constexpr int MenuEndWidth = 17;   // the space after them, with the arrow
static constexpr int MenuSeparatorHeight = 9;
int MenuItemHeight(int textHeight);
void DrawMenuPanel(Canvas&, Rect const&, Theme const&);
void DrawMenuSeparator(Canvas&, Rect const&, Theme const&);
// The bar behind a selected item.
void DrawMenuSelection(Canvas&, Rect const&, Theme const&);

// Windows
int FrameWidth(Theme const&, bool resizable);
// The look of Windows Vista has other places for frames of glass and for
// maximized windows.
struct WindowLook {
    bool glass { false };
    bool maximized { false };
};
WindowLayout LayoutWindow(int contentWidth, int contentHeight, int buttonCount, Theme const&, bool resizable = true, bool hasIcon = true, WindowLook = {});
TitleColors ColorsFor(WindowState, Theme const&);
void DrawWindowFrame(Canvas&, Rect const&, Theme const&, WindowState = WindowState::Active, bool resizable = true);
// Everything but the icon, the text and the buttons.
void DrawTitleBar(Canvas&, WindowLayout const&, Theme const&, WindowState, bool maximized = false);
// What flies between a window and its taskbar button: the start of a titlebar
// without buttons, whose gradient would be `fullWidth` long.
void DrawFlyingTitleBar(Canvas&, Rect const&, int fullWidth, Theme const&);
void DrawTitleButton(Canvas&, Rect const&, Theme const&, PixelGlyph, ButtonState const&, WindowState = WindowState::Active);

}

}
