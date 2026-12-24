/*
 * Copyright (c) 2018-2023, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2020, Sarah Taube <metalflakecobaltpaint@gmail.com>
 * Copyright (c) 2021-2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2022, Cameron Youell <cameronyouell@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "BevelPainter.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace Vitre32::BevelPainter {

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
    auto const light = theme[ThreedHighlight];
    auto const mid = theme[ThreedShadow1];
    auto const dark = theme[ThreedShadow2];
    auto const base = theme[Button];
    auto const inner = rect.Shrunken(1);

    switch (style) {
    case FrameStyle::Plain:
        DrawEdges(canvas, rect, mid, mid);
        break;
    case FrameStyle::RaisedPanel:
        DrawEdges(canvas, rect, light, mid);
        break;
    case FrameStyle::SunkenPanel:
        DrawEdges(canvas, rect, mid, light);
        break;
    case FrameStyle::RaisedBox:
        DrawEdges(canvas, rect, light, mid);
        DrawEdges(canvas, inner, mid, light);
        break;
    case FrameStyle::SunkenBox:
        DrawEdges(canvas, rect, mid, light);
        DrawEdges(canvas, inner, light, mid);
        break;
    case FrameStyle::RaisedContainer:
        DrawEdges(canvas, rect, light, dark);
        DrawEdges(canvas, inner, base, mid);
        break;
    case FrameStyle::SunkenContainer:
        DrawEdges(canvas, rect, mid, light);
        DrawEdges(canvas, inner, dark, base);
        break;
    }
}

static void DrawCoolbarButton(Canvas& canvas, Rect const& rect, Theme const& theme, ButtonState const& state)
{
    if (!state.enabled)
        return;
    auto const inner = rect.Shrunken(1);
    if (state.pressed || state.checked) {
        if (state.checked && !state.pressed)
            canvas.FillDither(inner, theme[Button].Lightened(1.3f), theme[Button]);
        else
            canvas.FillRect(inner, theme[Button]);
        DrawEdges(canvas, inner, theme[ThreedShadow1], theme[ThreedHighlight]);
    } else if (state.hovered) {
        canvas.FillRect(inner, theme[Button]);
        DrawEdges(canvas, inner, theme[ThreedHighlight], theme[ThreedShadow1]);
    }
}

void DrawButton(Canvas& canvas, Rect const& outer, Theme const& theme, ButtonStyle style, ButtonState const& state)
{
    if (style == ButtonStyle::Coolbar) {
        DrawCoolbarButton(canvas, outer, theme, state);
        return;
    }

    auto const light = theme[ThreedHighlight];
    auto const mid = theme[ThreedShadow1];
    auto const dark = theme[ThreedShadow2];
    auto const base = theme[state.hovered && state.enabled ? HoverHighlight : Button];

    auto rect = outer;
    if (state.outlined) {
        DrawEdges(canvas, outer, dark, dark);
        rect = outer.Shrunken(1);
    }
    auto const inner = rect.Shrunken(1);

    if (state.pressed || state.checked) {
        if (state.checked && !state.pressed)
            canvas.FillDither(inner, theme[Button].Lightened(1.3f), theme[Button]);
        else
            canvas.FillRect(inner, base);
        DrawEdges(canvas, rect, dark, light);
        DrawEdges(canvas, inner, mid, theme[Button]);
        return;
    }

    canvas.FillRect(rect, base);
    if (style == ButtonStyle::ThickCap) {
        DrawEdges(canvas, rect, base, dark);
        DrawEdges(canvas, inner, light, mid);
    } else {
        DrawEdges(canvas, rect, light, dark);
        DrawEdges(canvas, inner, base, mid);
    }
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

static std::span<std::string_view const> GlyphRows(PixelGlyph glyph)
{
    static constexpr std::string_view minimize[] = {
        "######",
        ".####.",
        "..##..",
    };
    static constexpr std::string_view maximize[] = {
        "..##..",
        ".####.",
        "######",
    };
    static constexpr std::string_view restore[] = {
        "..##..",
        ".####.",
        "######",
        "......",
        "######",
        ".####.",
        "..##..",
    };
    static constexpr std::string_view close[] = {
        "##....##",
        "###..###",
        ".######.",
        "..####..",
        "..####..",
        ".######.",
        "###..###",
        "##....##",
    };
    static constexpr std::string_view checkMark[] = {
        ".........",
        ".......#.",
        "......##.",
        ".....###.",
        ".##.###..",
        ".#####...",
        "..###....",
        "...#.....",
        ".........",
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
    }
    return {};
}

void DrawPixelGlyph(Canvas& canvas, Rect const& rect, PixelGlyph glyph, Color color)
{
    auto const rows = GlyphRows(glyph);
    if (rows.empty())
        return;
    int const x = rect.x + (rect.width - int(rows[0].size())) / 2;
    int const y = rect.y + (rect.height - int(rows.size())) / 2;
    DrawPixels(canvas, x, y, rows, '#', color);
}

void DrawCheckBox(Canvas& canvas, Rect const& rect, Theme const& theme, bool checked, bool enabled, bool pressed)
{
    canvas.FillRect(rect, theme[enabled ? Base : Window]);
    DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
    if (pressed)
        DrawEdges(canvas, rect.Shrunken(2), theme[ThreedShadow1], theme[ThreedShadow1]);
    if (checked)
        DrawPixelGlyph(canvas, rect, PixelGlyph::CheckMark, theme[enabled ? BaseText : ThreedShadow1]);
}

void DrawRadioButton(Canvas& canvas, int x, int y, Theme const& theme, bool checked, bool pressed)
{
    // o, i: outer and inner top-left arcs. O, I: outer and inner bottom-right
    // arcs. b: fill, p: fill or pressed ring, c: fill or dot.
    static constexpr std::string_view rows[] = {
        "....oooo....",
        "..ooiiiioo..",
        ".oiippppiiO.",
        ".oipbbbbpIO.",
        "oipbbccbbpIO",
        "oipbccccbpIO",
        "oipbccccbpIO",
        "oipbbccbbpIO",
        ".oipbbbbpIO.",
        ".oIIppppIIO.",
        "..OOIIIIOO..",
        "....OOOO....",
    };
    DrawPixels(canvas, x, y, rows, 'o', theme[ThreedShadow1]);
    DrawPixels(canvas, x, y, rows, 'i', theme[ThreedShadow2]);
    DrawPixels(canvas, x, y, rows, 'O', theme[ThreedHighlight]);
    DrawPixels(canvas, x, y, rows, 'I', theme[Button]);
    DrawPixels(canvas, x, y, rows, 'b', theme[Base]);
    DrawPixels(canvas, x, y, rows, 'p', theme[pressed ? ThreedShadow1 : Base]);
    DrawPixels(canvas, x, y, rows, 'c', theme[checked ? BaseText : Base]);
}

WindowLayout LayoutWindow(int contentWidth, int contentHeight, int buttonCount, Theme const& theme)
{
    int const border = theme[MetricRole::BorderThickness];
    int const titleHeight = theme[MetricRole::TitleHeight];
    int const buttonWidth = theme[MetricRole::TitleButtonWidth];
    int const buttonHeight = theme[MetricRole::TitleButtonHeight];

    WindowLayout layout;
    // One row of frame separates the titlebar from the content.
    layout.frame = { 0, 0, contentWidth + 2 * border, contentHeight + 2 * border + titleHeight + 1 };
    layout.titleBar = { border, border, contentWidth, titleHeight };
    layout.content = { border, border + titleHeight + 1, contentWidth, contentHeight };
    layout.icon = { border + 2, border + (titleHeight - 16) / 2 + 1, 16, 16 };

    int x = layout.titleBar.Right() - 2;
    int const y = border + (titleHeight - buttonHeight) / 2;
    for (int i = 0; i < buttonCount; ++i) {
        x -= buttonWidth;
        layout.buttons.push_back({ x, y, buttonWidth, buttonHeight });
    }

    int const textLeft = border + 3 + 16 + 2;
    int const textRight = buttonCount ? x - 3 : x;
    layout.text = { textLeft, border, std::max(0, textRight - textLeft), titleHeight };
    return layout;
}

TitleColors ColorsFor(WindowState state, Theme const& theme)
{
#define VITRE32_TITLE_COLORS(prefix)                                                           \
    TitleColors { theme[prefix##WindowTitle], theme[prefix##WindowTitleShadow],               \
        theme[prefix##WindowTitleStripes], theme[prefix##WindowBorder1], theme[prefix##WindowBorder2] }
    switch (state) {
    case WindowState::Active:
        return VITRE32_TITLE_COLORS(Active);
    case WindowState::Moving:
        return VITRE32_TITLE_COLORS(Moving);
    case WindowState::Highlighted:
        return VITRE32_TITLE_COLORS(Highlight);
    case WindowState::Inactive:
        break;
    }
    return VITRE32_TITLE_COLORS(Inactive);
#undef VITRE32_TITLE_COLORS
}

void DrawWindowFrame(Canvas& canvas, Rect const& rect, Theme const& theme)
{
    // Only the border: the content area may be transparent.
    int const border = std::min({ theme[MetricRole::BorderThickness], rect.width / 2, rect.height / 2 });
    auto const base = theme[Button];
    canvas.FillRect({ rect.x, rect.y, rect.width, border }, base);
    canvas.FillRect({ rect.x, rect.Bottom() - border, rect.width, border }, base);
    canvas.FillRect({ rect.x, rect.y + border, border, rect.height - 2 * border }, base);
    canvas.FillRect({ rect.Right() - border, rect.y + border, border, rect.height - 2 * border }, base);
    if (border >= 1)
        DrawEdges(canvas, rect, base, theme[ThreedShadow2]);
    if (border >= 2)
        DrawEdges(canvas, rect.Shrunken(1), theme[ThreedHighlight], theme[ThreedShadow1]);
}

void DrawTitleBar(Canvas& canvas, WindowLayout const& layout, Theme const& theme, WindowState state, int titleTextWidth)
{
    auto const colors = ColorsFor(state, theme);
    auto const& bar = layout.titleBar;
    canvas.FillHorizontalGradient(bar, colors.gradientStart, colors.gradientEnd);
    canvas.FillRect({ bar.x, bar.Bottom(), bar.width, 1 }, theme[Button]);

    int const left = layout.text.x + titleTextWidth + 4;
    int const right = layout.text.Right();
    if (colors.stripes.a == 0 || left >= right)
        return;
    for (int i = 2; i <= bar.height - 2; i += 2)
        canvas.FillRect({ left, bar.y + i, right - left + 1, 1 }, colors.stripes);
}

void DrawTitleButton(Canvas& canvas, Rect const& rect, Theme const& theme, PixelGlyph glyph, ButtonState const& state)
{
    DrawButton(canvas, rect, theme, ButtonStyle::Normal, state);
    int const offset = state.pressed ? 1 : 0;
    DrawPixelGlyph(canvas, rect.Translated(offset, offset), glyph, theme[state.enabled ? ButtonText : ThreedShadow1]);
}

}
