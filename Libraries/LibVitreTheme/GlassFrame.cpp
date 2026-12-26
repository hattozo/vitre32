// SPDX-License-Identifier: BSD-2-Clause
#include "GlassFrame.h"

#include <algorithm>
#include <cmath>

namespace Vitre::GlassFrame {

static int NumberOf(WindowState state) { return state == WindowState::Active ? 0 : 1; }

static double PercentOf(Skin const& skin, std::string const& part, char const* key, double fallback)
{
    auto const text = skin.Get(part, key);
    return text.empty() ? fallback : std::clamp(std::atoi(text.c_str()), 0, 100) / 100.0;
}

static char const* NameOf(WindowState state, bool maximized)
{
    if (maximized)
        return state == WindowState::Active ? "(maximized)" : "(maximizedinactive)";
    return state == WindowState::Active ? "(active)" : "(inactive)";
}

// The color on a gray without anything behind it
static Color Over(Color color, double opacity, int gray)
{
    auto const mix = [&](std::uint8_t c) { return std::uint8_t(std::lround(c * opacity + gray * (1 - opacity))); };
    return { mix(color.r), mix(color.g), mix(color.b) };
}

// Of the opacity that windows have, as measured with the usual color of Windows Vista
static constexpr double s_shellShare = 0.61;

static bool IsSeven(Skin const* skin) { return skin && skin->Has("taskband2.button"); }

// Windows 7 makes three shares of the intensity, which it writes to the registry as
// ColorizationColorBalance, ...AfterglowBalance and ...BlurBalance. The numbers are
// lines through what it writes there. `part` is how much of the color a window has.
static Tint TintOf7(Color color, double part, double stripes)
{
    double const x = color.a;
    double const own = x < 102 ? 5 : x < 189 ? 0.77647 * x - 74.976 : 0.535 * x - 31.5;
    double const glow = x < 102 ? 0.52632 * x - 8.947 : x < 189 ? std::max(0.0, 99.3 - 0.5255 * x) : 0;
    double const behind = std::max(0.0, 100 - own - std::max(0.0, glow));
    Tint tint { color, part * own / 100, stripes, std::max(0.0, glow) / 100, 1 - part * (1 - behind / 100) };
    return tint;
}

// The same on an even gray
static Color Over(Tint const& tint, int gray)
{
    auto const mix = [&](std::uint8_t c) { return std::uint8_t(std::lround(std::min(255.0, c * (tint.opacity + tint.glow * gray / 255) + gray * tint.behind))); };
    return { mix(tint.color.r), mix(tint.color.g), mix(tint.color.b) };
}

Tint ShellTintOf(Theme const& theme)
{
    auto const color = theme.GlassColor();
    if (IsSeven(theme.GetSkin()) && !theme.IsGlassOpaque())
        return TintOf7(color, 1, PercentOf(*theme.GetSkin(), "dwmwindow.reflections(active)", "opacity", 0));
    double const opacity = color.a / 255.0 * (IsSeven(theme.GetSkin()) ? 0.39 : s_shellShare);
    if (theme.IsGlassOpaque())
        return { Over(color, std::min(1.0, opacity * 2), 0x30), 1, 0 };
    return { color, opacity, 0 };
}

Tint TintOf(Theme const& theme, WindowState state, bool maximized)
{
    auto const color = theme.GlassColor();
    auto const* skin = theme.GetSkin();
    if (!skin)
        return { color, color.a / 255.0, 0 };
    auto const* name = NameOf(state, maximized);
    double const part = PercentOf(*skin, std::string("dwmwindow.topframe") + name, "colorizationopacity", 1);
    double const opacity = color.a / 255.0 * part;
    double const stripes = PercentOf(*skin, std::string("dwmwindow.reflections") + name, "opacity", 0);
    if (IsSeven(skin)) { // where maximized windows are of glass, too
        auto const tint = TintOf7(color, part, stripes);
        return theme.IsGlassOpaque() ? Tint { Over(tint, 0xd9), 1, stripes } : tint;
    }
    if (theme.IsGlassOpaque())
        return { Over(color, opacity, 0xd9), 1, stripes };
    if (!maximized)
        return { color, opacity, stripes };
    // The same on black
    auto const dark = [&](std::uint8_t c) { return std::uint8_t(std::lround(c * opacity)); };
    return { { dark(color.r), dark(color.g), dark(color.b) }, 1, stripes };
}

// Windows stretches the shadows from the middle of their first pixel to that of
// the last, so they are half a pixel nearer.
static void DrawSoft(Canvas& canvas, Rect const& rect, Skin const& skin, char const* part, int state, bool isFlat)
{
    auto const picture = skin.PictureOf(part, state);
    if (picture.pixels.empty() || rect.IsEmpty())
        return;
    auto soft = picture;
    auto const at = [&](int x, int y) { return picture.pixels[std::size_t(y * picture.width + x)]; };
    int const length = isFlat ? picture.height : picture.width;
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            double const from = 0.5 + ((isFlat ? y : x) + 0.5) * (length - 1) / length - 0.5;
            int const first = std::min(int(from), length - 1);
            int const second = std::min(first + 1, length - 1);
            double const weight = from - first;
            auto const a = isFlat ? at(x, first) : at(first, y);
            auto const b = isFlat ? at(x, second) : at(second, y);
            std::uint32_t mixed = 0;
            for (int shift = 0; shift < 32; shift += 8)
                mixed |= std::uint32_t(std::lround((a >> shift & 255) * (1 - weight) + (b >> shift & 255) * weight)) << shift;
            soft.pixels[std::size_t(y * picture.width + x)] = mixed;
        }
    }
    canvas.DrawPixels(rect, Skin::Stretched(soft, { 0, 0, soft.width, soft.height }, rect.width, rect.height, skin.SizingMargins(part), false).data());
}

void DrawShadow(Canvas& canvas, Rect const& f, Theme const& theme, WindowState state)
{
    auto const* skin = theme.GetSkin();
    if (!skin)
        return;
    int const number = NumberOf(state);
    DrawSoft(canvas, { f.x - ShadowLeft, f.y - ShadowTop, f.width + ShadowLeft + ShadowRight, ShadowTop }, *skin, "dwmwindow.topshadow", number, true);
    DrawSoft(canvas, { f.x - ShadowLeft, f.Bottom(), f.width + ShadowLeft + ShadowRight, ShadowBottom }, *skin, "dwmwindow.bottomshadow", number, true);
    DrawSoft(canvas, { f.x - ShadowLeft, f.y, ShadowLeft, f.height }, *skin, "dwmwindow.leftshadow", number, false);
    DrawSoft(canvas, { f.Right(), f.y, ShadowRight, f.height }, *skin, "dwmwindow.rightshadow", number, false);
}

void DrawBorder(Canvas& canvas, Rect const& f, Theme const& theme, WindowState state, bool maximized, int extended, int extendedBelow)
{
    auto const* skin = theme.GetSkin();
    if (!skin)
        return;
    int const number = NumberOf(state);
    int const border = StylePainter::FrameWidth(theme, true);
    int const top = border + theme[MetricRole::CaptionHeight] + 1 + extended;
    auto const* name = NameOf(state, maximized);

    // Light in the upper corners, and at the sides below the title
    auto const light = [&](char const* part, bool isRight) {
        double const opacity = PercentOf(*skin, std::string(part) + name, "opacity", 0);
        auto const size = skin->SizeOf(part);
        int const width = std::min(size.width, f.width - 2);
        int const height = std::min(size.height, f.height - 2);
        // Nothing over the content: along the title, and then along the side. The
        // first rows are shorter, because of the round corner.
        std::vector<Rect> pieces;
        for (int row = 0; row < CornerRadius; ++row) {
            double const down = CornerRadius - 0.5 - row;
            int const cut = std::max(0, int(std::ceil(CornerRadius - 1.25 - std::sqrt(CornerRadius * CornerRadius - down * down))));
            pieces.push_back({ isRight ? 0 : cut, row, width - cut, 1 });
        }
        pieces.push_back({ 0, CornerRadius, width, std::min(top, height) - CornerRadius });
        pieces.push_back({ isRight ? width - border : 0, top, border, height - top });
        for (Rect const& piece : pieces) {
            if (piece.height <= 0 || opacity == 0)
                continue;
            int const x = isRight ? f.Right() - 1 - width + piece.x : f.x + 1 + piece.x;
            skin->DrawPiece(canvas, { x, f.y + 1 + piece.y, piece.width, piece.height }, part, number, { (isRight ? size.width - width : 0) + piece.x, piece.y, piece.width, piece.height }, {}, opacity);
        }
    };
    if (!maximized) {
        light("dwmwindow.leftreflection", false);
        light("dwmwindow.rightreflection", true);
        double const opacity = PercentOf(*skin, std::string("dwmwindow.sidehighlight") + name, "opacity", 0);
        // It ends at a quarter of the content.
        int const height = (f.height - top - border - extendedBelow) / 4 + 6;
        for (int const x : { f.x + 2, f.Right() - border + 2 })
            skin->DrawFaded(canvas, { x, f.y + top - 6, border - 4, height }, "dwmwindow.sidehighlight", number, opacity);
    }

    // The picture of the top is the left border, a column to repeat, and the right
    // border. Each has nine columns, of which the seventh stands for the glass.
    int const bottom = border + extendedBelow;
    // If the whole window is glass, the lines around the content are left out: two rows
    // of each picture.
    bool const isWhole = extendedBelow > 0 && f.height - top - bottom <= 0;
    auto const outline = [&](char const* part, int y, int height, Skin::Margins margins, bool isTop) {
        auto size = skin->SizeOf(part);
        int const first = isWhole && !isTop ? 2 : 0;
        if (isWhole) {
            size.height -= 2;
            (isTop ? margins.bottom : margins.top) = 0;
        }
        int const half = size.width / 2;
        margins.left = border - 2;
        margins.right = 2;
        skin->DrawPiece(canvas, { f.x, y, border, height }, part, number, { 0, first, half, size.height }, margins);
        skin->DrawPiece(canvas, { f.x + border, y, f.width - 2 * border, height }, part, number, { half, first, 1, size.height }, { 0, 0, margins.top, margins.bottom });
        std::swap(margins.left, margins.right);
        skin->DrawPiece(canvas, { f.Right() - border, y, border, height }, part, number, { size.width - half, first, half, size.height }, margins);
    };
    outline("dwmwindow.topframe", f.y, top, { 0, 0, 6, 2 }, true);
    outline("dwmwindow.bottomframe", f.Bottom() - bottom, bottom, { 0, 0, 2, 6 }, false);
    if (isWhole)
        return;
    skin->Draw(canvas, { f.x, f.y + top, border, f.height - top - bottom }, "dwmwindow.leftframe", number);
    skin->Draw(canvas, { f.Right() - border, f.y + top, border, f.height - top - bottom }, "dwmwindow.rightframe", number);
}

void DrawOutline(Canvas& canvas, Rect const& sheet, Theme const& theme)
{
    // That of a window, but the line around the content and the light at the sides
    // are further inside.
    static constexpr int thick = 2;
    std::vector<std::uint32_t> pixels(std::size_t(sheet.width) * std::size_t(sheet.height));
    PixelCanvas inner(pixels.data(), sheet.width, sheet.height, sheet.width);
    DrawBorder(inner, { 0, 0, sheet.width, sheet.height }, theme, WindowState::Active, false);
    for (int y = thick; y < sheet.height - thick; ++y) {
        for (int x = thick; x < sheet.width - thick; ++x) {
            // The corners are round.
            int const fromSide = std::min(x, sheet.width - 1 - x);
            int const fromEnd = std::min(y, sheet.height - 1 - y);
            if (fromSide + fromEnd >= CornerRadius)
                pixels[std::size_t(y * sheet.width + x)] = 0;
        }
    }
    canvas.DrawPixels(sheet, pixels.data());
}

void DrawPane(Canvas& canvas, Rect const& frame, Theme const& theme, WindowState state, int border)
{
    // The one of a window without the rows of its title
    int const full = StylePainter::FrameWidth(theme, true);
    int const cut = std::max(0, full - border);
    int const title = theme[MetricRole::CaptionHeight] + 1 + cut;
    int const width = frame.width + 2 * cut;
    int const height = frame.height + title + cut;
    if (frame.IsEmpty() || border < 3)
        return;
    std::vector<std::uint32_t> all(std::size_t(width) * std::size_t(height));
    PixelCanvas window(all.data(), width, height, width);
    DrawBorder(window, { 0, 0, width, height }, theme, state, false);
    // What is outside of the line around the content stays there.
    int const outer = border - 2;
    std::vector<std::uint32_t> pixels(std::size_t(frame.width) * std::size_t(frame.height));
    for (int y = 0; y < frame.height; ++y) {
        int const fromY = y < outer ? y : y < frame.height - outer ? y + title : y + title + cut;
        for (int x = 0; x < frame.width; ++x) {
            int const fromX = x < outer ? x : x < frame.width - outer ? x + cut : x + 2 * cut;
            pixels[std::size_t(y * frame.width + x)] = all[std::size_t(fromY * width + fromX)];
        }
    }
    canvas.DrawPixels(frame, pixels.data());
}

void DrawTitleLight(Canvas& canvas, Rect const& text, Theme const& theme, WindowState state)
{
    auto const* skin = theme.GetSkin();
    if (!skin || text.IsEmpty())
        return;
    auto const reach = skin->ContentMargins("dwmwindow.textglow");
    skin->DrawFaded(canvas, { text.x - reach.left, text.y - reach.top, text.width + reach.left + reach.right, text.height + reach.top + reach.bottom }, "dwmwindow.textglow", 0, state == WindowState::Active ? 1 : 0.85);
}

static std::string ButtonPart(PixelGlyph glyph, ButtonPlace place, WindowState window)
{
    bool const isActive = window == WindowState::Active;
    if (glyph == PixelGlyph::Close)
        return std::string("dwmwindow.closebutton") + (isActive ? "filled" : "") + (place == ButtonPlace::Alone ? "alone" : "");
    return std::string("dwmwindow.button") + (isActive ? "filled" : "") + (place == ButtonPlace::Left ? "end" : "");
}

void DrawButton(Canvas& canvas, Rect const& rect, Theme const& theme, PixelGlyph glyph, ButtonPlace place, ButtonState state, WindowState window)
{
    auto const* skin = theme.GetSkin();
    if (!skin)
        return;
    skin->Draw(canvas, rect, ButtonPart(glyph, place, window), int(state));
    auto const* name = glyph == PixelGlyph::Close ? "dwmwindow.closeglyph96"
        : glyph == PixelGlyph::Minimize           ? "dwmwindow.minimizeglyph96"
        : glyph == PixelGlyph::Restore            ? "dwmwindow.restoreglyph96"
                                                  : "dwmwindow.maximizeglyph96";
    auto const size = skin->SizeOf(name);
    // In the middle of what the lines around it leave
    auto const reach = skin->ContentMargins(ButtonPart(glyph, place, window));
    int const width = rect.width - reach.left - reach.right;
    int const height = rect.height - reach.top - reach.bottom;
    skin->Draw(canvas, { rect.x + reach.left + (width - size.width) / 2, rect.y + reach.top + (height - size.height) / 2, size.width, size.height }, name, int(state));
}

void DrawButtonLight(Canvas& canvas, Rect const& button, Theme const& theme, PixelGlyph glyph, ButtonPlace place, double strength)
{
    auto const* skin = theme.GetSkin();
    if (!skin || strength <= 0)
        return;
    // The bright line around the row of buttons is not a part of them.
    auto inner = button;
    if (place == ButtonPlace::Left || place == ButtonPlace::Alone) {
        ++inner.x;
        --inner.width;
    }
    if (place == ButtonPlace::Right || place == ButtonPlace::Alone)
        --inner.width;
    skin->DrawFaded(canvas, { inner.x - LightSide, button.y - LightTop, inner.width + 2 * LightSide, LightHeight }, glyph == PixelGlyph::Close ? "dwmwindow.closeglow" : "dwmwindow.buttonglow", 0, strength);
}

}
