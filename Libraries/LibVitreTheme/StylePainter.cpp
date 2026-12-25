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

void DrawFrame(Canvas& canvas, Rect const& rect, Theme const& theme, FrameStyle style)
{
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

void DrawCheckBox(Canvas& canvas, Rect const& rect, Theme const& theme, bool checked, bool enabled, bool pressed)
{
    canvas.FillRect(rect, theme[enabled && !pressed ? Window : ButtonFace]);
    DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
    if (checked)
        DrawPixelGlyph(canvas, rect, PixelGlyph::CheckMark, theme[enabled ? WindowText : ButtonShadow]);
}

void DrawRadioButton(Canvas& canvas, int x, int y, Theme const& theme, bool checked, bool enabled, bool pressed)
{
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
    auto const rect = state.pressed ? in.Translated(1, 1) : in;
    if (!state.enabled)
        DrawArrow(canvas, rect.Translated(1, 1), direction, rows, theme[ButtonHilight]);
    DrawArrow(canvas, rect, direction, rows, theme[state.enabled ? ButtonText : ButtonShadow]);
}

void DrawScrollTrack(Canvas& canvas, Rect const& rect, Theme const& theme, bool pressed)
{
    auto const inverted = [](Color c) { return Color { std::uint8_t(~c.r), std::uint8_t(~c.g), std::uint8_t(~c.b), c.a }; };
    if (theme[Scrollbar] != theme[ButtonFace])
        canvas.FillRect(rect, pressed ? inverted(theme[Scrollbar]) : theme[Scrollbar]);
    else if (pressed)
        canvas.FillDither(rect, inverted(theme[ButtonHilight]), inverted(theme[ButtonFace]));
    else
        FillHalftone(canvas, rect, theme);
}

void DrawTab(Canvas& canvas, Rect const& r, Theme const& theme, bool below)
{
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
    DrawEtchedLine(canvas, { rect.x + 1, rect.y, rect.width - 2, rect.height }, theme, true);
}

void DrawMenuSelection(Canvas& canvas, Rect const& rect, Theme const& theme) { canvas.FillRect(rect, theme[Hilight]); }

int FrameWidth(Theme const& theme, bool resizable)
{
    // The edge has two pixels, and a line in the color of windows follows.
    return resizable ? theme[MetricRole::BorderWidth] + 3 : 3;
}

WindowLayout LayoutWindow(int contentWidth, int contentHeight, int buttonCount, Theme const& theme, bool resizable, bool hasIcon)
{
    int const border = FrameWidth(theme, resizable);
    int const titleHeight = theme[MetricRole::CaptionHeight];
    int const buttonWidth = theme[MetricRole::CaptionWidth] - 2;
    int const buttonHeight = titleHeight - 4;

    WindowLayout layout;
    // One row of frame separates the titlebar from the content.
    layout.frame = { 0, 0, contentWidth + 2 * border, contentHeight + 2 * border + titleHeight + 1 };
    layout.titleBar = { border, border, contentWidth, titleHeight };
    layout.content = { border, border + titleHeight + 1, contentWidth, contentHeight };
    if (hasIcon)
        layout.icon = { border + 2, border + (titleHeight - 16) / 2, 16, 16 };

    int x = layout.titleBar.Right() - 2;
    for (int i = 0; i < buttonCount; ++i) {
        x -= buttonWidth;
        layout.buttons.push_back({ x, border + 2, buttonWidth, buttonHeight });
        if (i == 0)
            x -= 2; // Close stands apart
    }
    int const textLeft = hasIcon ? layout.icon.Right() + 2 : border + 2;
    layout.text = { textLeft, border, std::max(0, x - 2 - textLeft), titleHeight };
    return layout;
}

TitleColors ColorsFor(WindowState state, Theme const& theme)
{
    if (state == WindowState::Active)
        return { theme[TitleText], theme[ActiveTitle], theme[GradientActiveTitle] };
    return { theme[InactiveTitleText], theme[InactiveTitle], theme[GradientInactiveTitle] };
}

void DrawWindowFrame(Canvas& canvas, Rect const& rect, Theme const& theme, WindowState state, bool resizable)
{
    // Only the border: the content area may be transparent.
    int const border = std::min({ FrameWidth(theme, resizable), rect.width / 2, rect.height / 2 });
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

void DrawTitleBar(Canvas& canvas, WindowLayout const& layout, Theme const& theme, WindowState state)
{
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

void DrawTitleButton(Canvas& canvas, Rect const& rect, Theme const& theme, PixelGlyph glyph, ButtonState const& state)
{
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
