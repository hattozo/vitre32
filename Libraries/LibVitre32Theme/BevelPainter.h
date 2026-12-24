/*
 * Copyright (c) 2018-2023, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2020, Sarah Taube <metalflakecobaltpaint@gmail.com>
 * Copyright (c) 2021-2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2022, Cameron Youell <cameronyouell@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The geometry follows SerenityOS's ClassicStylePainter and ClassicWindowTheme.
 */
#pragma once

#include "Canvas.h"
#include "Theme.h"

#include <vector>

namespace Vitre32 {

enum class FrameStyle {
    Plain,
    RaisedBox,       // etched ridge
    RaisedContainer, // 2px raised
    RaisedPanel,     // 1px raised
    SunkenBox,       // etched groove
    SunkenContainer, // 2px sunken: text boxes and lists
    SunkenPanel,     // 1px sunken: status bars
};

enum class ButtonStyle {
    Normal,
    ThickCap, // scrollbar buttons
    Coolbar,  // toolbar buttons: flat until hovered
};

struct ButtonState {
    bool enabled { true };
    bool hovered { false };
    bool pressed { false };
    bool checked { false };
    bool outlined { false }; // focused, or the default button
};

enum class WindowState { Active, Inactive, Moving, Highlighted };

enum class PixelGlyph { Minimize, Maximize, Restore, Close, CheckMark };

struct TitleColors {
    Color text;
    Color shadow;
    Color stripes;
    Color gradientStart;
    Color gradientEnd;
};

// Where the parts of a decorated window go, relative to the frame's corner.
struct WindowLayout {
    Rect frame;
    Rect titleBar;
    Rect icon;
    Rect text;                 // the title and its stripes end before the buttons
    std::vector<Rect> buttons; // from right to left
    Rect content;
};

namespace BevelPainter {

void DrawFrame(Canvas&, Rect const&, Theme const&, FrameStyle);
void DrawButton(Canvas&, Rect const&, Theme const&, ButtonStyle, ButtonState const&);
void DrawCheckBox(Canvas&, Rect const&, Theme const&, bool checked, bool enabled, bool pressed);
// Radio buttons are always 12x12.
void DrawRadioButton(Canvas&, int x, int y, Theme const&, bool checked, bool pressed);

void DrawPixelGlyph(Canvas&, Rect const& centeredIn, PixelGlyph, Color);

WindowLayout LayoutWindow(int contentWidth, int contentHeight, int buttonCount, Theme const&);
TitleColors ColorsFor(WindowState, Theme const&);
void DrawWindowFrame(Canvas&, Rect const&, Theme const&);
// Everything but the icon, the text and the buttons. The stripes begin after
// a title of the given width.
void DrawTitleBar(Canvas&, WindowLayout const&, Theme const&, WindowState, int titleTextWidth);
void DrawTitleButton(Canvas&, Rect const&, Theme const&, PixelGlyph, ButtonState const&);

}

}
