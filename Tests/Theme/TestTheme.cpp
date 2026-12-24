// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32Theme/BevelPainter.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>

using namespace Vitre32;

namespace {

struct Image {
    int width;
    int height;
    std::vector<std::uint32_t> pixels;
    PixelCanvas canvas;

    // Starts out magenta, so that unpainted pixels show.
    Image(int w, int h)
        : width(w)
        , height(h)
        , pixels(std::size_t(w * h), 0xffff00ff)
        , canvas(pixels.data(), w, h, w)
    {
    }

    std::uint32_t At(int x, int y) const { return pixels[std::size_t(y * width + x)] & 0xffffff; }

    // One letter per pixel, for the Default theme's bevel colors.
    std::string Row(int y, int x0, int x1) const
    {
        std::string s;
        for (int x = x0; x < x1; ++x)
            s += Letter(At(x, y));
        return s;
    }
    std::string Column(int x, int y0, int y1) const
    {
        std::string s;
        for (int y = y0; y < y1; ++y)
            s += Letter(At(x, y));
        return s;
    }

    static char Letter(std::uint32_t color)
    {
        switch (color) {
        case 0xffffff:
            return 'w';
        case 0xd4d0c8:
            return '.';
        case 0x808080:
            return '8';
        case 0x404040:
            return '4';
        case 0x000000:
            return '#';
        case 0x6e2209:
            return 's';
        case 0xff00ff:
            return '!';
        default:
            return '?';
        }
    }
};

}

TEST(ColorParses)
{
    CHECK(Color::Parse("#d4d0c8") == Color::FromRgb(0xd4d0c8));
    CHECK((Color::Parse("#f4ca9e3c") == Color { 0xf4, 0xca, 0x9e, 0x3c }));
    CHECK(Color::Parse("#88c") == Color::FromRgb(0x8888cc));
    CHECK(Color::Parse("white") == Color::FromRgb(0xffffff));
    for (auto const* bad : { "", "#", "#12345", "#gggggg", "#-12345", "nocolor" })
        CHECK(!Color::Parse(bad));
    CHECK(Color::FromRgb(0x0a246a).ToString() == "#0a246a");
    CHECK((Color { 1, 2, 3, 4 }.ToString() == "#01020304"));
    CHECK(Color::FromRgb(0xd4d0c8).Lightened(1.3f) == Color::FromRgb(0xffffff));
}

TEST(ThemesLoad)
{
    Theme const builtIn;
    CHECK(builtIn.Name() == "Default");
    CHECK(builtIn[ColorRole::DesktopBackground] == Color::FromRgb(0x505050));
    CHECK(builtIn[MetricRole::TitleHeight] == 19);

    for (auto const* name : { "Default", "Redmond98", "DarkVitre32" }) {
        auto const path = XdgPaths::FindResource(std::string("Themes/") + name + ".ini");
        CHECK(path && Theme::Load(*path));
    }
    CHECK(Theme::Load(*XdgPaths::FindResource("Themes/Default.ini")) == builtIn);
    CHECK(Theme::Load(*XdgPaths::FindResource("Themes/Redmond98.ini"))->Name() == "Redmond 98");
    CHECK(Theme::Load(*XdgPaths::FindResource("Themes/DarkVitre32.ini"))->Name() == "Dark Vitre32");

    // Default.ini must define every role, or the built-in theme has gaps.
    auto const file = ConfigFile::Load(*XdgPaths::FindResource("Themes/Default.ini"));
    for (int i = 0; i < int(ColorRole::Count); ++i) {
        auto const text = file->Get("Colors", ToString(ColorRole(i)));
        CHECK(text && Color::Parse(*text));
    }
    for (int i = 0; i < int(MetricRole::Count); ++i)
        CHECK(file->GetInt("Metrics", ToString(MetricRole(i))));
    for (int i = 0; i < int(FlagRole::Count); ++i)
        CHECK(file->GetBool("Flags", ToString(FlagRole(i))));
}

TEST(ThemeToleratesBadFiles)
{
    auto const theme = Theme::FromConfig(ConfigFile::Parse(
        "[Colors]\nWindow=nonsense\nBase=#010203\n[Metrics]\nTitleHeight=-5\nBorderThickness=99999"));
    CHECK(theme[ColorRole::Window] == Theme()[ColorRole::Window]);
    CHECK(theme[ColorRole::Base] == Color::FromRgb(0x010203));
    CHECK(theme[ColorRole::ActiveWindowTitleStripes].a == 0);
    CHECK(theme[MetricRole::TitleHeight] == 8);
    CHECK(theme[MetricRole::BorderThickness] == 128);
}

TEST(ThemeRoundTrips)
{
    auto file = ConfigFile::Parse("# mine\n[Menu]\nName=&Default\n[Other]\nkeep=me\n");
    Theme theme;
    theme.Set(ColorRole::Selection, Color::FromRgb(0x123456));
    theme.WriteTo(file);
    CHECK(Theme::FromConfig(ConfigFile::Parse(file.ToString())) == theme);
    CHECK(file.Get("Menu", "Name") == "&Default");
    CHECK(file.Get("Other", "keep") == "me");
    CHECK(file.ToString().starts_with("# mine\n"));
}

TEST(ActiveThemePath)
{
    ::setenv("XDG_CONFIG_HOME", "/nonexistent", 1);
    ::unsetenv("VITRE32_THEME");
    CHECK(Theme::ActivePath().filename() == "Default.ini");
    ::setenv("VITRE32_THEME", "Redmond98", 1);
    CHECK(Theme::ActivePath().filename() == "Redmond98.ini");
    ::setenv("VITRE32_THEME", "../Themes/Redmond98", 1);
    CHECK(Theme::ActivePath().filename() == "Default.ini");
    ::setenv("VITRE32_THEME", "/some/Theme.ini", 1);
    CHECK(Theme::ActivePath() == "/some/Theme.ini");
    ::unsetenv("VITRE32_THEME");
}

// The expected strings below were read from SerenityOS's own screenshot,
// https://serenityos.org/screenshot-b36968c.png. The File Manager window there
// begins at (571, 3) and is 451 pixels wide.
TEST(WindowMatchesSerenityScreenshot)
{
    Theme const theme;
    auto const layout = BevelPainter::LayoutWindow(443, 60, 3, theme);
    CHECK(layout.frame.width == 451);
    Image image(layout.frame.width, layout.frame.height);
    BevelPainter::DrawWindowFrame(image.canvas, layout.frame, theme);
    BevelPainter::DrawTitleBar(image.canvas, layout, theme, WindowState::Active, 160);
    BevelPainter::DrawTitleButton(image.canvas, layout.buttons[0], theme, PixelGlyph::Close, {});
    BevelPainter::DrawTitleButton(image.canvas, layout.buttons[1], theme, PixelGlyph::Maximize, {});
    BevelPainter::DrawTitleButton(image.canvas, layout.buttons[2], theme, PixelGlyph::Minimize, {});

    int const bottom = layout.frame.height;
    CHECK(image.Row(50, 0, 4) == ".w..");
    CHECK(image.Row(50, 447, 451) == "..84");
    CHECK(image.Column(200, 0, 4) == ".w..");
    CHECK(image.Column(200, bottom - 4, bottom) == "..84");

    // Titlebar: rows 4 to 22, dark stripes on every other row, then a gap row.
    CHECK(image.Column(229, 4, 24) == "??s?s?s?s?s?s?s?s??.");
    // Stripes end at x = 968 in the screenshot, and the buttons begin at 971.
    CHECK(image.At(968 - 571, 9 - 3) == 0x6e2209);
    CHECK(image.At(969 - 571, 9 - 3) != 0x6e2209);
    CHECK((layout.buttons[2] == Rect { 971 - 571, 9 - 3, 15, 15 }));
    CHECK((layout.buttons[0] == Rect { 1001 - 571, 9 - 3, 15, 15 }));

    std::string_view const minimize[] = {
        "wwwwwwwwwwwwww4", "w............84", "w............84", "w............84", "w............84",
        "w............84", "w...######...84", "w....####....84", "w.....##.....84", "w............84",
        "w............84", "w............84", "w............84", "w88888888888884", "444444444444444"
    };
    std::string_view const maximize[] = {
        "wwwwwwwwwwwwww4", "w............84", "w............84", "w............84", "w............84",
        "w............84", "w.....##.....84", "w....####....84", "w...######...84", "w............84",
        "w............84", "w............84", "w............84", "w88888888888884", "444444444444444"
    };
    std::string_view const close[] = {
        "wwwwwwwwwwwwww4", "w............84", "w............84", "w..##....##..84", "w..###..###..84",
        "w...######...84", "w....####....84", "w....####....84", "w...######...84", "w..###..###..84",
        "w..##....##..84", "w............84", "w............84", "w88888888888884", "444444444444444"
    };
    for (int y = 0; y < 15; ++y) {
        CHECK(image.Row(6 + y, 400, 415) == minimize[y]);
        CHECK(image.Row(6 + y, 415, 430) == maximize[y]);
        CHECK(image.Row(6 + y, 430, 445) == close[y]);
    }

    // The content area is left untouched.
    CHECK(image.At(layout.content.x, layout.content.y) == 0xff00ff);
    CHECK(image.At(layout.content.Right() - 1, layout.content.Bottom() - 1) == 0xff00ff);
    CHECK(std::count(image.pixels.begin(), image.pixels.end(), 0xffff00ffu) == 443 * 60);
}

TEST(FramesMatchSerenityScreenshot)
{
    Theme const theme;
    Image image(20, 20);
    BevelPainter::DrawFrame(image.canvas, { 0, 0, 20, 20 }, theme, FrameStyle::SunkenContainer);
    CHECK(image.Column(10, 0, 3) == "84!");
    CHECK(image.Column(10, 17, 20) == "!.w");
    CHECK(image.Row(10, 0, 3) == "84!");
    CHECK(image.Row(10, 17, 20) == "!.w");

    BevelPainter::DrawFrame(image.canvas, { 0, 0, 20, 20 }, theme, FrameStyle::SunkenBox);
    CHECK(image.Column(10, 0, 2) == "8w");
    CHECK(image.Column(10, 18, 20) == "8w");
}

TEST(PressedAndCheckedButtons)
{
    Theme const theme;
    Image image(20, 20);
    BevelPainter::DrawButton(image.canvas, { 0, 0, 20, 20 }, theme, ButtonStyle::Normal, { .pressed = true });
    CHECK(image.Row(10, 0, 20) == "48.................w");
    BevelPainter::DrawButton(image.canvas, { 0, 0, 20, 20 }, theme, ButtonStyle::Normal, { .checked = true });
    CHECK(image.Row(10, 0, 20) == "48.w.w.w.w.w.w.w.w.w" || image.Row(10, 0, 20) == "48w.w.w.w.w.w.w.w..w");
    BevelPainter::DrawButton(image.canvas, { 0, 0, 20, 20 }, theme, ButtonStyle::Normal, { .outlined = true });
    CHECK(image.Row(10, 0, 20) == "4w...............844");
}

TEST(PixelCanvasClipsAndBlends)
{
    Image image(4, 4);
    image.canvas.FillRect({ -5, -5, 100, 100 }, Color::FromRgb(0x000000));
    CHECK(std::count(image.pixels.begin(), image.pixels.end(), 0xff000000u) == 16);
    image.canvas.FillRect({ 3, 3, -2, 5 }, Color::FromRgb(0xffffff));
    image.canvas.FillRect({ 9, 9, 5, 5 }, Color::FromRgb(0xffffff));
    CHECK(std::count(image.pixels.begin(), image.pixels.end(), 0xff000000u) == 16);
    image.canvas.FillRect({ 0, 0, 1, 1 }, { 255, 255, 255, 128 });
    CHECK(image.pixels[0] == 0xff808080);

    // On a transparent buffer the result is premultiplied.
    image.pixels[1] = 0;
    image.canvas.FillRect({ 1, 0, 1, 1 }, { 255, 0, 0, 128 });
    CHECK(image.pixels[1] == 0x80800000);
}
