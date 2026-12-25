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
 */
#include "StylePainter.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string_view>

namespace Vitre::StylePainter {

using enum ColorRole;

// A one-pixel outline. The top-right and bottom-left corners take the
// bottom-right color.
static void DrawEdges(Canvas& canvas, Rect const& r, Color topLeft, Color bottomRight)
{
    if (r.width < 2 || r.height < 2)
        return;
    canvas.FillRect({ r.x, r.y, r.width - 1, 1 }, topLeft);
    canvas.FillRect({ r.x, r.y + 1, 1, r.height - 2 }, topLeft);
    canvas.FillRect({ r.x, r.Bottom() - 1, r.width, 1 }, bottomRight);
    canvas.FillRect({ r.Right() - 1, r.y, 1, r.height - 1 }, bottomRight);
}

// The order that most buttons have in Windows
static int StateNumber(ButtonState const& state, bool hasDefault = false)
{
    return !state.enabled ? 3 : state.pressed ? 2 : state.hovered ? 1 : hasDefault && state.isDefault ? 4 : 0;
}

void DrawFrame(Canvas& canvas, Rect const& rect, Theme const& theme, FrameStyle style)
{
    if (auto const* skin = theme.GetSkin()) {
        switch (style) {
        case FrameStyle::SunkenContainer:
            // One line and an empty one
            DrawEdges(canvas, rect, skin->ColorOf("edit", "bordercolor", theme[ButtonShadow]), skin->ColorOf("edit", "bordercolor", theme[ButtonShadow]));
            DrawEdges(canvas, rect.Shrunken(1), theme[Window], theme[Window]);
            return;
        case FrameStyle::SunkenBox:
            if (skin->Draw(canvas, rect, "button.groupbox"))
                return;
            break;
        case FrameStyle::RaisedContainer:
            DrawEdges(canvas, rect, theme[ButtonShadow], theme[ButtonShadow]);
            DrawEdges(canvas, rect.Shrunken(1), theme[Menu], theme[Menu]);
            return;
        case FrameStyle::SunkenPanel:
            return; // status bars have pictures behind their text
        default:
            break;
        }
    }
    auto const hilight = theme[ButtonHilight];
    auto const light = theme[ButtonLight];
    auto const shadow = theme[ButtonShadow];
    auto const dark = theme[ButtonDkShadow];
    auto const inner = rect.Shrunken(1);

    switch (style) {
    case FrameStyle::Plain:
        DrawEdges(canvas, rect, theme[WindowFrame], theme[WindowFrame]);
        break;
    case FrameStyle::RaisedPanel:
        DrawEdges(canvas, rect, hilight, shadow);
        break;
    case FrameStyle::SunkenPanel:
        DrawEdges(canvas, rect, shadow, hilight);
        break;
    case FrameStyle::RaisedBox:
        DrawEdges(canvas, rect, light, dark);
        DrawEdges(canvas, inner, dark, light);
        break;
    case FrameStyle::SunkenBox:
        DrawEdges(canvas, rect, shadow, hilight);
        DrawEdges(canvas, inner, hilight, shadow);
        break;
    case FrameStyle::RaisedContainer:
        DrawEdges(canvas, rect, light, dark);
        DrawEdges(canvas, inner, hilight, shadow);
        break;
    case FrameStyle::SunkenContainer:
        DrawEdges(canvas, rect, shadow, hilight);
        DrawEdges(canvas, inner, dark, light);
        break;
    }
}

// The brush of checked buttons and scrollbars.
static void FillHalftone(Canvas& canvas, Rect const& rect, Theme const& theme) { canvas.FillDither(rect, theme[ButtonHilight], theme[ButtonFace]); }

static void DrawToolButton(Canvas& canvas, Rect const& rect, Theme const& theme, ButtonState const& state)
{
    if (state.pressed || state.checked) {
        if (state.checked && !state.pressed && !state.hovered)
            FillHalftone(canvas, rect.Shrunken(1), theme);
        DrawEdges(canvas, rect, theme[ButtonShadow], theme[ButtonHilight]);
    } else if (state.hovered && state.enabled) {
        DrawEdges(canvas, rect, theme[ButtonHilight], theme[ButtonShadow]);
    }
}

void DrawButton(Canvas& canvas, Rect const& outer, Theme const& theme, ButtonStyle style, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin()) {
        // Normal, hot, pressed, disabled, checked, hot and checked
        int const six = state.checked && state.enabled && !state.pressed ? (state.hovered ? 5 : 4) : StateNumber(state);
        switch (style) {
        case ButtonStyle::Push:
            if (skin->Draw(canvas, outer, "button.pushbutton", state.checked && state.enabled ? 2 : StateNumber(state, true)))
                return;
            break;
        case ButtonStyle::Tool:
            // Nothing is there until the pointer comes.
            if (six == 0 || six == 3 || skin->Draw(canvas, outer, "toolbar.button", six))
                return;
            break;
        case ButtonStyle::Task:
            if (skin->Draw(canvas, outer, "taskband::toolbar.button", six))
                return;
            break;
        case ButtonStyle::Caption:
            if (skin->Draw(canvas, outer, "header.headeritem", StateNumber(state)))
                return;
            break;
        case ButtonStyle::Scroll:
            if (skin->Draw(canvas, outer, "combobox.dropdownbutton", StateNumber(state)))
                return;
            break;
        }
    }
    if (style == ButtonStyle::Tool) {
        DrawToolButton(canvas, outer, theme, state);
        return;
    }
    auto const hilight = theme[ButtonHilight];
    auto const light = theme[ButtonLight];
    auto const shadow = theme[ButtonShadow];
    auto const dark = theme[ButtonDkShadow];

    auto rect = outer;
    if (style == ButtonStyle::Push && (state.isDefault || state.pressed)) {
        DrawEdges(canvas, outer, theme[WindowFrame], theme[WindowFrame]);
        rect = outer.Shrunken(1);
    }
    auto const inner = rect.Shrunken(1);
    canvas.FillRect(rect, theme[ButtonFace]);

    if (state.pressed && style != ButtonStyle::Caption && style != ButtonStyle::Task) {
        DrawEdges(canvas, rect, shadow, shadow); // flat
        return;
    }
    if (state.pressed || state.checked) {
        if (state.checked && !state.pressed)
            FillHalftone(canvas, inner, theme);
        if (state.checked && style == ButtonStyle::Task)
            canvas.FillRect({ inner.x + 1, inner.y + 1, inner.width - 2, 1 }, hilight);
        DrawEdges(canvas, rect, dark, hilight);
        DrawEdges(canvas, inner, shadow, light);
        return;
    }
    // Buttons are lighter outside, which Windows calls soft.
    bool const soft = style != ButtonStyle::Scroll;
    DrawEdges(canvas, rect, soft ? hilight : light, dark);
    DrawEdges(canvas, inner, soft ? light : hilight, shadow);
}

// Draws the pixels of `rows` that are equal to `key`.
static void DrawPixels(Canvas& canvas, int x, int y, std::span<std::string_view const> rows, char key, Color color)
{
    for (std::size_t row = 0; row < rows.size(); ++row) {
        for (std::size_t column = 0; column < rows[row].size(); ++column) {
            if (rows[row][column] == key)
                canvas.FillRect({ x + int(column), y + int(row), 1, 1 }, color);
        }
    }
}

// As Marlett draws them at the usual size.
static std::span<std::string_view const> GlyphRows(PixelGlyph glyph)
{
    static constexpr std::string_view minimize[] = {
        "######",
        "######",
    };
    static constexpr std::string_view maximize[] = {
        "#########",
        "#########",
        "#.......#",
        "#.......#",
        "#.......#",
        "#.......#",
        "#.......#",
        "#.......#",
        "#########",
    };
    static constexpr std::string_view restore[] = {
        "..######",
        "..######",
        "..#....#",
        "######.#",
        "######.#",
        "#....###",
        "#....#..",
        "#....#..",
        "######..",
    };
    static constexpr std::string_view close[] = {
        "##....##",
        ".##..##.",
        "..####..",
        "...##...",
        "..####..",
        ".##..##.",
        "##....##",
    };
    static constexpr std::string_view checkMark[] = {
        "......#",
        ".....##",
        "#...###",
        "##.###.",
        "#####..",
        ".###...",
        "..#....",
    };
    static constexpr std::string_view bullet[] = {
        ".####.",
        "######",
        "######",
        "######",
        "######",
        ".####.",
    };
    switch (glyph) {
    case PixelGlyph::Minimize:
        return minimize;
    case PixelGlyph::Maximize:
        return maximize;
    case PixelGlyph::Restore:
        return restore;
    case PixelGlyph::Close:
        return close;
    case PixelGlyph::CheckMark:
        return checkMark;
    case PixelGlyph::Bullet:
        return bullet;
    }
    return {};
}

static void DrawGlyphAt(Canvas& canvas, int x, int y, PixelGlyph glyph, Color color, int scale)
{
    auto const rows = GlyphRows(glyph);
    for (std::size_t row = 0; row < rows.size(); ++row) {
        for (std::size_t column = 0; column < rows[row].size(); ++column) {
            if (rows[row][column] == '#')
                canvas.FillRect({ x + int(column) * scale, y + int(row) * scale, scale, scale }, color);
        }
    }
}

void DrawPixelGlyph(Canvas& canvas, Rect const& rect, PixelGlyph glyph, Color color, int scale)
{
    auto const rows = GlyphRows(glyph);
    if (rows.empty())
        return;
    int const x = rect.x + (rect.width - int(rows[0].size()) * scale) / 2;
    int const y = rect.y + (rect.height - int(rows.size()) * scale) / 2;
    DrawGlyphAt(canvas, x, y, glyph, color, scale);
}

void DrawCheckBox(Canvas& canvas, Rect const& rect, Theme const& theme, Check check, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, "button.checkbox", int(check) * 4 + StateNumber(state)))
        return;
    bool const checked = check == Check::Yes;
    bool const enabled = state.enabled;
    bool const pressed = state.pressed;
    if (check == Check::Partly) {
        DrawCheckBox(canvas, rect, theme, Check::No, state);
        DrawPixelGlyph(canvas, rect, PixelGlyph::CheckMark, theme[ButtonShadow]);
        return;
    }
    canvas.FillRect(rect, theme[enabled && !pressed ? Window : ButtonFace]);
    DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
    if (checked)
        DrawPixelGlyph(canvas, rect, PixelGlyph::CheckMark, theme[enabled ? WindowText : ButtonShadow]);
}

int RadioButtonSize(Theme const& theme)
{
    auto const* skin = theme.GetSkin();
    return skin && skin->Has("button.radiobutton") ? skin->SizeOf("button.radiobutton").width : 12;
}

void DrawRadioButton(Canvas& canvas, int x, int y, Theme const& theme, ButtonState const& state)
{
    int const size = RadioButtonSize(theme);
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, { x, y, size, size }, "button.radiobutton", (state.checked ? 4 : 0) + StateNumber(state)))
        return;
    bool const checked = state.checked;
    bool const enabled = state.enabled;
    bool const pressed = state.pressed;
    // o, i: outer and inner top-left arcs. O, I: outer and inner bottom-right
    // arcs. b: inside, c: inside or the dot.
    static constexpr std::string_view rows[] = {
        "....oooo....",
        "..ooiiiioo..",
        ".oiibbbbiiO.",
        ".oibbbbbbIO.",
        "oibbbccbbbIO",
        "oibbccccbbIO",
        "oibbccccbbIO",
        "oibbbccbbbIO",
        ".oibbbbbbIO.",
        ".oIIbbbbIIO.",
        "..OOIIIIOO..",
        "....OOOO....",
    };
    auto const inside = theme[enabled && !pressed ? Window : ButtonFace];
    DrawPixels(canvas, x, y, rows, 'o', theme[ButtonShadow]);
    DrawPixels(canvas, x, y, rows, 'i', theme[ButtonDkShadow]);
    DrawPixels(canvas, x, y, rows, 'O', theme[ButtonHilight]);
    DrawPixels(canvas, x, y, rows, 'I', theme[ButtonLight]);
    DrawPixels(canvas, x, y, rows, 'b', inside);
    DrawPixels(canvas, x, y, rows, 'c', checked ? theme[enabled ? WindowText : ButtonShadow] : inside);
}

void DrawArrow(Canvas& canvas, Rect const& in, Arrow direction, int rows, Color color)
{
    int const cx = in.x + (in.width - 1) / 2;
    int const cy = in.y + (in.height - 1) / 2;
    int const start = -(rows / 2);
    for (int i = 0; i < rows; ++i) {
        int const length = 2 * i + 1;
        switch (direction) {
        case Arrow::Up:
            canvas.FillRect({ cx - i, cy + start + i, length, 1 }, color);
            break;
        case Arrow::Down:
            canvas.FillRect({ cx - i, cy + start + rows - 1 - i, length, 1 }, color);
            break;
        case Arrow::Left:
            canvas.FillRect({ cx + start + i, cy - i, 1, length }, color);
            break;
        case Arrow::Right:
            canvas.FillRect({ cx + start + rows - 1 - i, cy - i, 1, length }, color);
            break;
        }
    }
}

void DrawArrow(Canvas& canvas, Rect const& in, Theme const& theme, Arrow direction, int rows, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin(); skin && in.width > 9 && in.height > 9) {
        // The whole button of a scrollbar
        static constexpr int s_first[] = { 0, 4, 8, 12 };
        if (skin->Draw(canvas, in, "scrollbar.arrowbtn", s_first[int(direction)] + StateNumber(state)))
            return;
    }
    auto const rect = state.pressed ? in.Translated(1, 1) : in;
    if (!state.enabled)
        DrawArrow(canvas, rect.Translated(1, 1), direction, rows, theme[ButtonHilight]);
    DrawArrow(canvas, rect, direction, rows, theme[state.enabled ? ButtonText : ButtonShadow]);
}

void DrawScrollThumb(Canvas& canvas, Rect const& rect, Theme const& theme, bool horizontal, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, horizontal ? "scrollbar.thumbbtnhorz" : "scrollbar.thumbbtnvert", StateNumber(state))) {
        auto const* gripper = horizontal ? "scrollbar.gripperhorz" : "scrollbar.grippervert";
        auto const size = skin->SizeOf(gripper);
        if ((horizontal ? rect.width - size.width : rect.height - size.height) > 6)
            skin->Draw(canvas, rect, gripper, StateNumber(state));
        return;
    }
    DrawButton(canvas, rect, theme, ButtonStyle::Scroll, { .enabled = state.enabled });
}

void DrawHeader(Canvas& canvas, Rect const& rect, Theme const& theme, ButtonState const& state) { DrawButton(canvas, rect, theme, ButtonStyle::Caption, state); }

void DrawDropButton(Canvas& canvas, Rect const& rect, Theme const& theme, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, "combobox.dropdownbutton", StateNumber(state)))
        return;
    DrawButton(canvas, rect, theme, ButtonStyle::Scroll, state);
    DrawArrow(canvas, rect, theme, Arrow::Down, ScrollArrowRows(rect.width), state);
}

void DrawSpinButton(Canvas& canvas, Rect const& rect, Theme const& theme, bool up, ButtonState const& state)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, up ? "spin.up" : "spin.down", StateNumber(state)))
        return;
    DrawButton(canvas, rect, theme, ButtonStyle::Scroll, state);
    DrawArrow(canvas, rect, theme, up ? Arrow::Up : Arrow::Down, 3, state);
}

void DrawScrollTrack(Canvas& canvas, Rect const& rect, Theme const& theme, bool pressed, bool horizontal)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, horizontal ? "scrollbar.lowertrackhorz" : "scrollbar.lowertrackvert", pressed ? 2 : 0))
        return;
    auto const inverted = [](Color c) { return Color { std::uint8_t(~c.r), std::uint8_t(~c.g), std::uint8_t(~c.b), c.a }; };
    if (theme[Scrollbar] != theme[ButtonFace])
        canvas.FillRect(rect, pressed ? inverted(theme[Scrollbar]) : theme[Scrollbar]);
    else if (pressed)
        canvas.FillDither(rect, inverted(theme[ButtonHilight]), inverted(theme[ButtonFace]));
    else
        FillHalftone(canvas, rect, theme);
}

void DrawTab(Canvas& canvas, Rect const& r, Theme const& theme, bool below, bool selected, bool hovered, TabEdge edge)
{
    if (auto const* skin = theme.GetSkin(); skin && !below) {
        int const state = selected ? 2 : hovered ? 1 : 0;
        // Those at an edge continue the outline of the page below them.
        auto const* part = edge == TabEdge::Left ? "tab.toptabitemleftedge" : edge == TabEdge::Right ? "tab.toptabitemrightedge" : "tab.tabitem";
        if (skin->Draw(canvas, r, part, state) || skin->Draw(canvas, r, "tab.tabitem", state))
            return;
    }
    auto const hilight = theme[ButtonHilight];
    auto const shadow = theme[ButtonShadow];
    auto const dark = theme[ButtonDkShadow];
    int const right = r.Right();
    if (below) {
        canvas.FillRect({ r.x + 1, r.y, r.width - 2, r.height - 1 }, theme[ButtonFace]);
        canvas.FillRect({ r.x + 2, r.Bottom() - 2, r.width - 4, 1 }, shadow);
        canvas.FillRect({ r.x + 2, r.Bottom() - 1, r.width - 4, 1 }, dark);
        canvas.FillRect({ r.x, r.y, 1, r.height - 2 }, hilight);
        canvas.FillRect({ r.x + 1, r.Bottom() - 2, 1, 1 }, dark);
        canvas.FillRect({ right - 2, r.y, 1, r.height - 2 }, shadow);
        canvas.FillRect({ right - 1, r.y, 1, r.height - 2 }, dark);
        canvas.FillRect({ right - 2, r.Bottom() - 2, 1, 1 }, dark);
        return;
    }
    canvas.FillRect({ r.x + 1, r.y + 1, r.width - 2, r.height - 1 }, theme[ButtonFace]);
    canvas.FillRect({ r.x + 2, r.y, r.width - 4, 1 }, hilight);
    canvas.FillRect({ r.x + 1, r.y + 1, 1, 1 }, hilight);
    canvas.FillRect({ r.x, r.y + 2, 1, r.height - 2 }, hilight);
    canvas.FillRect({ right - 2, r.y + 2, 1, r.height - 2 }, shadow);
    canvas.FillRect({ right - 2, r.y + 1, 1, 1 }, dark);
    canvas.FillRect({ right - 1, r.y + 2, 1, r.height - 2 }, dark);
}

void DrawProgress(Canvas& canvas, Rect const& inside, Theme const& theme, double progress, bool horizontal, bool fromEnd)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("progress.chunk")) {
        int const total = horizontal ? inside.width : inside.height;
        int const filled = int(progress * total);
        for (int at = 0; at < filled; at += 8) {
            int const length = std::min(6, total - at);
            int const start = fromEnd ? total - at - length : at;
            skin->Draw(canvas, horizontal ? Rect { inside.x + start, inside.y, length, inside.height } : Rect { inside.x, inside.y + start, inside.width, length }, horizontal ? "progress.chunk" : "progress.chunkvert");
        }
        return;
    }
    // Blocks, of which the last one may be cut off by the end.
    int const thickness = horizontal ? inside.height : inside.width;
    int const total = horizontal ? inside.width : inside.height;
    int const block = std::max(2, thickness * 2 / 3);
    int const step = block + 2;
    int const filled = int(progress * total);
    for (int at = 0; at < filled; at += step) {
        int const length = std::min(block, total - at);
        int const start = fromEnd ? total - at - length : at;
        canvas.FillRect(horizontal ? Rect { inside.x + start, inside.y, length, thickness } : Rect { inside.x, inside.y + start, thickness, length }, theme[Hilight]);
    }
}

void DrawEtchedLine(Canvas& canvas, Rect const& rect, Theme const& theme, bool horizontal)
{
    if (horizontal) {
        int const y = rect.y + rect.height / 2 - 1;
        canvas.FillRect({ rect.x, y, rect.width, 1 }, theme[ButtonShadow]);
        canvas.FillRect({ rect.x, y + 1, rect.width, 1 }, theme[ButtonHilight]);
    } else {
        int const x = rect.x + rect.width / 2 - 1;
        canvas.FillRect({ x, rect.y, 1, rect.height }, theme[ButtonShadow]);
        canvas.FillRect({ x + 1, rect.y, 1, rect.height }, theme[ButtonHilight]);
    }
}

void DrawToolTip(Canvas& canvas, Rect const& rect, Theme const& theme)
{
    // That of Windows XP is plain, and has no such picture in use.
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("startmiddle::button") && skin->Draw(canvas, rect, "tooltip.standard"))
        return;
    canvas.FillRect(rect, theme[WindowFrame]);
    canvas.FillRect(rect.Shrunken(1), theme[InfoWindow]);
}

int MenuItemHeight(int textHeight) { return std::max(textHeight, 13) + 4; }

void DrawMenuPanel(Canvas& canvas, Rect const& rect, Theme const& theme)
{
    canvas.FillRect(rect, theme[Menu]);
    DrawFrame(canvas, rect, theme, FrameStyle::RaisedContainer);
}

void DrawMenuSeparator(Canvas& canvas, Rect const& rect, Theme const& theme)
{
    if (theme.GetSkin()) {
        // Menus are flat.
        canvas.FillRect({ rect.x + 1, rect.y + rect.height / 2, rect.width - 2, 1 }, theme[ButtonShadow]);
        return;
    }
    DrawEtchedLine(canvas, { rect.x + 1, rect.y, rect.width - 2, rect.height }, theme, true);
}

void DrawMenuSelection(Canvas& canvas, Rect const& rect, Theme const& theme) { canvas.FillRect(rect, theme[Hilight]); }

int FrameWidth(Theme const& theme, bool resizable)
{
    // In Vista, that of dialogs is as wide as the others.
    if (int const padded = theme.PaddedBorder())
        return theme[MetricRole::BorderWidth] + 3 + padded;
    // The edge has two pixels, and a line in the color of windows follows.
    return resizable ? theme[MetricRole::BorderWidth] + 3 : 3;
}

WindowLayout LayoutWindow(int contentWidth, int contentHeight, int buttonCount, Theme const& theme, bool resizable, bool hasIcon, WindowLook look)
{
    int const border = FrameWidth(theme, resizable);
    int const titleHeight = theme[MetricRole::CaptionHeight];
    bool const hasSkin = theme.GetSkin();
    int const buttonWidth = hasSkin ? titleHeight - 4 : theme[MetricRole::CaptionWidth] - 2;
    int const buttonHeight = titleHeight - 4;

    WindowLayout layout;
    // One row of frame separates the titlebar from the content.
    layout.frame = { 0, 0, contentWidth + 2 * border, contentHeight + 2 * border + titleHeight + 1 };
    layout.titleBar = { border, border, contentWidth, titleHeight };
    layout.content = { border, border + titleHeight + 1, contentWidth, contentHeight };
    if (theme.PaddedBorder() && hasSkin) {
        // Measured in Windows Vista
        int const beyond = look.maximized ? border : 0; // the screen
        int const right = layout.frame.width;
        if (look.glass) {
            int const top = look.maximized ? beyond - 1 : 1;
            int x = right - (look.maximized ? 10 : 6);
            for (int i = 0; i < buttonCount; ++i) {
                // The bright line around all of them counts as a part of the outer ones.
                int const width = i == 0 ? 44 : i == buttonCount - 1 ? 26 : 25;
                x -= width;
                layout.buttons.push_back({ x, top, width, titleHeight - 1 });
            }
        } else {
            int const width = buttonHeight * 28 / 15;
            int x = right - border - 2;
            for (int i = 0; i < buttonCount; ++i) {
                x -= width;
                layout.buttons.push_back({ x, border + 2, width, buttonHeight });
                x -= 2;
            }
        }
        int const left = border + (!look.glass ? 2 : look.maximized ? 1 : 0);
        int const middle = (titleHeight - 19) / 2;
        int const y = middle + border + (!look.glass ? 1 : look.maximized ? 2 : -2);
        if (hasIcon)
            layout.icon = { left, y, 16, 16 };
        int const textLeft = hasIcon ? left + (look.glass ? 21 : 20) : border + 1;
        int const textRight = layout.buttons.empty() ? right - border : layout.buttons.back().x - 4;
        layout.text = { textLeft, y + (look.glass ? 0 : 1), std::max(0, textRight - textLeft), 15 };
        return layout;
    }
    if (hasIcon)
        layout.icon = { border + (hasSkin ? 3 : 2), border + (titleHeight - 16) / 2 + (hasSkin ? 1 : 0), 16, 16 };

    int x = layout.titleBar.Right() - 2;
    for (int i = 0; i < buttonCount; ++i) {
        x -= buttonWidth;
        // One pixel lower than the middle, because of the round corners
        layout.buttons.push_back({ x, border + 2 - (hasSkin ? 1 : 0), buttonWidth, buttonHeight });
        if (i == 0 || hasSkin)
            x -= 2; // Close stands apart
    }
    int const textLeft = hasIcon ? layout.icon.Right() + (hasSkin ? 4 : 2) : border + (hasSkin ? 4 : 2);
    layout.text = { textLeft, border, std::max(0, x - 2 - textLeft), titleHeight };
    return layout;
}

TitleColors ColorsFor(WindowState state, Theme const& theme)
{
    if (auto const* skin = theme.GetSkin(); skin && state == WindowState::Active && !theme.PaddedBorder()) // Vista has no shadow there
        return { theme[TitleText], theme[ActiveTitle], theme[GradientActiveTitle], skin->ColorOf("window", "textshadowcolor", { 0, 0, 0, 0 }) };
    if (state == WindowState::Active)
        return { theme[TitleText], theme[ActiveTitle], theme[GradientActiveTitle] };
    return { theme[InactiveTitleText], theme[InactiveTitle], theme[GradientInactiveTitle] };
}

void DrawWindowFrame(Canvas& canvas, Rect const& rect, Theme const& theme, WindowState state, bool resizable)
{
    // Only the border: the content area may be transparent.
    int const border = std::min({ FrameWidth(theme, resizable), rect.width / 2, rect.height / 2 });
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("window.caption")) {
        // The caption covers the upper end, and DrawTitleBar() draws it.
        int const top = border + theme[MetricRole::CaptionHeight] + 1;
        int const number = state == WindowState::Active ? 0 : 1;
        int const height = std::max(0, rect.height - top - border);
        skin->Draw(canvas, { rect.x, rect.y + top, border, height }, "window.frameleft", number);
        skin->Draw(canvas, { rect.Right() - border, rect.y + top, border, height }, "window.frameright", number);
        skin->Draw(canvas, { rect.x, rect.Bottom() - border, rect.width, border }, "window.framebottom", number);
        return;
    }
    auto const fill = [&](Rect const& r, int width, Color color) {
        canvas.FillRect({ r.x, r.y, r.width, width }, color);
        canvas.FillRect({ r.x, r.Bottom() - width, r.width, width }, color);
        canvas.FillRect({ r.x, r.y + width, width, r.height - 2 * width }, color);
        canvas.FillRect({ r.Right() - width, r.y + width, width, r.height - 2 * width }, color);
    };
    fill(rect, border, theme[ButtonFace]);
    if (resizable && border > 3)
        fill(rect.Shrunken(2), border - 3, theme[state == WindowState::Active ? ActiveBorder : InactiveBorder]);
    DrawFrame(canvas, rect, theme, FrameStyle::RaisedContainer);
}

void DrawTitleBar(Canvas& canvas, WindowLayout const& layout, Theme const& theme, WindowState state, bool maximized)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("window.caption")) {
        // With the border on top and at the sides. When maximized, those are beyond
        // the screen.
        bool const hasOwn = maximized && skin->Has("window.maxcaption");
        skin->Draw(canvas, { 0, 0, layout.frame.width, layout.content.y }, hasOwn ? "window.maxcaption" : "window.caption", state == WindowState::Active ? 0 : 1);
        return;
    }
    auto const colors = ColorsFor(state, theme);
    auto const& bar = layout.titleBar;
    // The spaces of the icon and the buttons have one color each.
    int const unit = theme[MetricRole::CaptionWidth];
    int const start = std::min(bar.width, layout.icon.IsEmpty() ? 0 : unit);
    int const end = std::max(start, bar.width - int(layout.buttons.size()) * unit);
    canvas.FillRect({ bar.x, bar.y, start, bar.height }, colors.gradientStart);
    canvas.FillHorizontalGradient({ bar.x + start, bar.y, end - start, bar.height }, colors.gradientStart, colors.gradientEnd);
    canvas.FillRect({ bar.x + end, bar.y, bar.width - end, bar.height }, colors.gradientEnd);
    canvas.FillRect({ bar.x, bar.Bottom(), bar.width, 1 }, theme[ButtonFace]);
}

void DrawFlyingTitleBar(Canvas& canvas, Rect const& bar, int fullWidth, Theme const& theme)
{
    if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, bar, "window.caption"))
        return;
    auto const colors = ColorsFor(WindowState::Active, theme);
    int const start = std::min(bar.width, theme[MetricRole::CaptionWidth]);
    int const length = std::max(1, fullWidth - start);
    canvas.FillRect({ bar.x, bar.y, start, bar.height }, colors.gradientStart);
    int const width = std::min(length, bar.width - start);
    canvas.FillHorizontalGradient({ bar.x + start, bar.y, width, bar.height }, colors.gradientStart,
        colors.gradientStart.MixedWith(colors.gradientEnd, float(width) / float(length)));
}

// What Marlett looks like in larger buttons, measured in Windows 2000.
static void DrawLargeGlyph(Canvas& canvas, Rect const& rect, PixelGlyph glyph, Color color)
{
    double const size = rect.height * 0.84; // of the font
    int const bottom = rect.Bottom() - int(std::lround(rect.height * 0.2));
    int const thick = size < 19 ? 2 : size < 23 ? 3 : 4;
    int const thin = size < 23 ? 1 : 2;
    int const cross = 2 * int(std::lround((size * 0.68 - 1) / 2)) + 1;
    int const crossX = rect.x + (rect.width - cross) / 2;
    auto const box = [&](Rect const& area) {
        canvas.FillRect({ area.x, area.y, area.width, thick }, color);
        canvas.FillRect({ area.x, area.y, thin, area.height }, color);
        canvas.FillRect({ area.Right() - thin, area.y, thin, area.height }, color);
        canvas.FillRect({ area.x, area.Bottom() - thin, area.width, thin }, color);
    };
    int const width = int(std::lround(size * 0.76));
    int const left = rect.x + (rect.width - width) / 2;
    switch (glyph) {
    case PixelGlyph::Minimize: {
        int const height = size < 20 ? 2 : size < 30 ? 3 : 4;
        canvas.FillRect({ crossX, bottom - height, int(std::lround(size / 2)), height }, color);
        break;
    }
    case PixelGlyph::Close: {
        int const reach = size < 21 ? 1 : size < 30 ? 2 : 3;
        for (int i = 0; i < cross; ++i) {
            int const from = std::max(0, i - reach);
            int const to = std::min(cross - 1, i + reach);
            canvas.FillRect({ crossX + from, bottom - cross + i, to - from + 1, 1 }, color);
            canvas.FillRect({ crossX + cross - 1 - to, bottom - cross + i, to - from + 1, 1 }, color);
        }
        break;
    }
    case PixelGlyph::Maximize:
        box({ left, bottom - width + 1, width, width - 1 });
        break;
    case PixelGlyph::Restore: {
        // Two of them, the first one before the other
        int const each = int(std::lround(width * 0.73));
        int const height = int(std::lround(width * 0.62));
        Rect const front { left, bottom - height, each, height };
        Rect const back { left + width - each, bottom - width + 1, each, height };
        canvas.FillRect({ back.x, back.y, back.width, thick }, color);
        canvas.FillRect({ back.x, back.y, thin, front.y - back.y }, color);
        canvas.FillRect({ back.Right() - thin, back.y, thin, back.height }, color);
        canvas.FillRect({ front.Right(), back.Bottom() - thin, back.Right() - front.Right(), thin }, color);
        box(front);
        break;
    }
    default:
        break;
    }
}

void DrawTitleButton(Canvas& canvas, Rect const& rect, Theme const& theme, PixelGlyph glyph, ButtonState const& state, WindowState window)
{
    if (auto const* skin = theme.GetSkin()) {
        auto const* part = glyph == PixelGlyph::Close ? "window.closebutton" : glyph == PixelGlyph::Minimize ? "window.minbutton" : glyph == PixelGlyph::Restore ? "window.restorebutton" : "window.maxbutton";
        // The second half is for windows without the focus.
        if (skin->Draw(canvas, rect, part, StateNumber(state) + (window == WindowState::Active ? 0 : 4)))
            return;
    }
    DrawButton(canvas, rect, theme, ButtonStyle::Caption, state);
    int const offset = state.pressed ? 1 : 0;
    // Usually, a button has 16x14 pixels.
    bool const isLarge = rect.height > 14;
    int const left = glyph == PixelGlyph::Maximize || glyph == PixelGlyph::Restore ? 3 : 4;
    int const top = glyph == PixelGlyph::Minimize ? 9 : glyph == PixelGlyph::Close ? 3 : 2;
    auto const draw = [&](int by, Color color) {
        if (isLarge)
            DrawLargeGlyph(canvas, { rect.x + by, rect.y + by, rect.width, rect.height }, glyph, color);
        else
            DrawGlyphAt(canvas, rect.x + (rect.width - 16) / 2 + left + by, rect.y + (rect.height - 14) / 2 + top + by, glyph, color, 1);
    };
    if (!state.enabled)
        draw(1, theme[ButtonHilight]);
    draw(offset, theme[state.enabled ? ButtonText : ButtonShadow]);
}

}
