// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreTheme/StylePainter.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>

using namespace Vitre;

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

    // One letter per pixel, for the colors of Windows Standard.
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
        case 0x0a246a:
            return 'n';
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

TEST(SchemesLoad)
{
    Theme const builtIn;
    CHECK(builtIn.Name() == "Windows Standard");
    CHECK(builtIn[ColorRole::Background] == Color::FromRgb(0x3a6ea5));
    CHECK(builtIn[MetricRole::CaptionHeight] == 18);
    CHECK((builtIn[FontRole::Caption] == ThemeFont { "Tahoma", 11, true, false }));
    CHECK(!builtIn.IsDark());

    // The file must define everything, or the built-in theme has gaps.
    auto const path = XdgPaths::FindResource("Schemes/Windows Standard.ini");
    CHECK(path && Theme::Load(*path) == builtIn);
    auto const file = ConfigFile::Load(*path);
    for (int i = 0; i < int(ColorRole::Count); ++i) {
        auto const text = file->Get("Colors", ToString(ColorRole(i)));
        CHECK(text && Color::Parse(*text));
    }
    for (int i = 0; i < int(MetricRole::Count); ++i)
        CHECK(file->GetInt("Metrics", ToString(MetricRole(i))));
    for (int i = 0; i < int(FontRole::Count); ++i)
        CHECK(ThemeFont::Parse(file->Get("Fonts", ToString(FontRole(i))).value_or("")));
}

TEST(SchemeToleratesBadFiles)
{
    auto const theme = Theme::FromConfig(ConfigFile::Parse(
        "[Colors]\nButtonFace=nonsense\nWindow=#010203\nActiveTitle=#112233\n[Metrics]\nCaptionHeight=-5\nBorderWidth=99999\n[Fonts]\nMenu=,,\nIcon=Arial,-14,700,1"));
    CHECK(theme[ColorRole::ButtonFace] == Theme()[ColorRole::ButtonFace]);
    CHECK(theme[ColorRole::Window] == Color::FromRgb(0x010203));
    // Without a second color, the titlebar has only one.
    CHECK(theme[ColorRole::GradientActiveTitle] == Color::FromRgb(0x112233));
    CHECK(theme[MetricRole::CaptionHeight] == 8);
    CHECK(theme[MetricRole::BorderWidth] == 50);
    CHECK(theme[FontRole::Menu] == Theme()[FontRole::Menu]);
    CHECK((theme[FontRole::Icon] == ThemeFont { "Arial", 14, true, true }));
}

TEST(SchemeRoundTrips)
{
    auto file = ConfigFile::Parse("# mine\n[Theme]\nName=Old\n[Other]\nkeep=me\n");
    Theme theme;
    theme.SetName("Mine");
    theme.Set(ColorRole::Hilight, Color::FromRgb(0x123456));
    theme.Set(FontRole::Icon, { "Arial", 14, true, true });
    theme.WriteTo(file);
    CHECK(Theme::FromConfig(ConfigFile::Parse(file.ToString())) == theme);
    CHECK(file.Get("Other", "keep") == "me");
    CHECK(file.ToString().starts_with("# mine\n"));
}

TEST(ActiveSchemePath)
{
    ::setenv("XDG_CONFIG_HOME", "/nonexistent", 1);
    ::unsetenv("VITRE_SCHEME");
    CHECK(Theme::ActivePath().filename() == "Windows Standard.ini");
    ::setenv("VITRE_SCHEME", "NoSuchScheme", 1);
    CHECK(Theme::ActivePath().filename() == "Windows Standard.ini");
    ::setenv("VITRE_SCHEME", "../Schemes/Other", 1);
    CHECK(Theme::ActivePath().filename() == "Windows Standard.ini");
    ::setenv("VITRE_SCHEME", "/some/Scheme.ini", 1);
    CHECK(Theme::ActivePath() == "/some/Scheme.ini");
    ::unsetenv("VITRE_SCHEME");
}

// With BorderWidth 1 and captions of 18 pixels, SM_CXSIZEFRAME is 4 and
// SM_CYCAPTION is 19 in Windows 2000.
TEST(UserChoosesTheColorOfGlass)
{
    auto const text = "[Style]\nSkin=Glass\nGlass=true\nGlassColor=#45409efe\n";
    auto theme = Theme::FromConfig(ConfigFile::Parse(text));
    CHECK((theme.GlassColor() == Color { 0x40, 0x9e, 0xfe, 0x45 }) && !theme.IsGlassOpaque());
    // Something that is no color changes nothing.
    CHECK((Theme::FromConfig(ConfigFile::Parse("[Style]\nGlassColor=#zz409efe\n")).GlassColor().g == 0x9e));
    // The taskbar has less of it, and more of a stronger one.
    auto const weak = GlassFrame::ShellTintOf(theme);
    auto const strong = GlassFrame::ShellTintOf(Theme::FromConfig(ConfigFile::Parse("[Style]\nGlassColor=#a8ce0f0f\n")));
    CHECK(weak.opacity > 0.15 && weak.opacity < 0.18 && strong.opacity > 2 * weak.opacity && strong.color.r == 0xce);
}

TEST(WindowHasTheGeometryOfWindows)
{
    Theme const theme;
    auto const layout = StylePainter::LayoutWindow(200, 60, 3, theme);
    CHECK((layout.frame == Rect { 0, 0, 208, 60 + 8 + 19 }));
    CHECK((layout.content == Rect { 4, 23, 200, 60 }));
    CHECK((layout.buttons[0] == Rect { 186, 6, 16, 14 }));
    CHECK((layout.buttons[1] == Rect { 168, 6, 16, 14 })); // apart from Close
    CHECK((layout.buttons[2] == Rect { 152, 6, 16, 14 })); // but not from this
    CHECK(StylePainter::LayoutWindow(200, 60, 1, theme, false).content.x == 3);

    Image image(layout.frame.width, layout.frame.height);
    StylePainter::DrawWindowFrame(image.canvas, layout.frame, theme);
    StylePainter::DrawTitleBar(image.canvas, layout, theme, WindowState::Active);
    StylePainter::DrawTitleButton(image.canvas, layout.buttons[0], theme, PixelGlyph::Close, {});
    StylePainter::DrawTitleButton(image.canvas, layout.buttons[1], theme, PixelGlyph::Maximize, {});
    StylePainter::DrawTitleButton(image.canvas, layout.buttons[2], theme, PixelGlyph::Minimize, { .pressed = true });

    CHECK(image.Row(50, 0, 4) == ".w..");
    CHECK(image.Row(50, 204, 208) == "..84");
    CHECK(image.Column(100, 0, 4) == ".w..");
    CHECK(image.Column(100, 83, 87) == "..84");
    CHECK(image.At(4, 10) == 0x0a246a);
    CHECK(image.At(203, 4) != 0x0a246a); // the gradient
    CHECK(image.At(100, 22) == 0xd4d0c8);

    std::string_view const close[] = {
        "wwwwwwwwwwwwwww4", "w.............84", "w.............84", "w...##....##..84", "w....##..##...84", "w.....####....84", "w......##.....84",
        "w.....####....84", "w....##..##...84", "w...##....##..84", "w.............84", "w.............84", "w88888888888884", "4444444444444444"
    };
    std::string_view const maximize[] = {
        "wwwwwwwwwwwwwww4", "w.............84", "w..#########..84", "w..#########..84", "w..#.......#..84", "w..#.......#..84", "w..#.......#..84",
        "w..#.......#..84", "w..#.......#..84", "w..#.......#..84", "w..#########..84", "w.............84", "w88888888888884", "4444444444444444"
    };
    std::string_view const pressedMinimize[] = {
        "444444444444444w", "48888888888888.w", "48.............w", "48.............w", "48.............w", "48.............w", "48.............w",
        "48.............w", "48.............w", "48.............w", "48...######....w", "48...######....w", "4..............w", "wwwwwwwwwwwwwwww"
    };
    for (int y = 0; y < 14; ++y) {
        if (y != 12) { // the row that ends with the shadow's corner
            CHECK(image.Row(6 + y, 186, 202) == close[y]);
            CHECK(image.Row(6 + y, 168, 184) == maximize[y]);
            CHECK(image.Row(6 + y, 152, 168) == pressedMinimize[y]);
        }
    }
    CHECK(image.Row(18, 186, 202) == "w888888888888884");

    // The content area is left untouched.
    CHECK(std::count(image.pixels.begin(), image.pixels.end(), 0xffff00ffu) == 200 * 60);
}

// Where the colors change in a real titlebar of Windows 2000: Display
// Properties, which is 398 pixels wide inside and has two buttons.
// Measured in Windows Vista: a window of 600x409 with a content of 584x373
TEST(GlassHasTheGeometryOfVista)
{
    auto const* data = std::getenv("VITRE_TEST_DATA");
    CHECK(data);
    auto const before = std::string(std::getenv("VITRE_RES_DIR") ? std::getenv("VITRE_RES_DIR") : "");
    ::setenv("VITRE_RES_DIR", data, 1);
    auto const theme = Theme::Load(std::filesystem::path(data) / "Schemes/Plain Glass.ini");
    CHECK(theme && theme->HasGlass() && theme->PaddedBorder() == 4 && !Theme().HasGlass());
    CHECK((theme->GlassColor() == Color { 0, 0, 255, 128 }));
    auto const layout = StylePainter::LayoutWindow(584, 373, 3, *theme, true, true, { .glass = true });
    CHECK((layout.frame == Rect { 0, 0, 600, 409 }) && (layout.content == Rect { 8, 28, 584, 373 }));
    CHECK((layout.buttons == std::vector<Rect> { { 550, 1, 44, 18 }, { 525, 1, 25, 18 }, { 499, 1, 26, 18 } }));
    CHECK((layout.icon == Rect { 8, 6, 16, 16 }) && layout.text.x == 29);
    auto const large = StylePainter::LayoutWindow(800, 550, 3, *theme, true, true, { .glass = true, .maximized = true });
    CHECK((large.buttons[0] == Rect { 762, 7, 44, 18 })); // eight more than on the screen
    auto const basic = StylePainter::LayoutWindow(584, 373, 3, *theme);
    CHECK((basic.buttons == std::vector<Rect> { { 562, 10, 28, 15 }, { 532, 10, 28, 15 }, { 502, 10, 28, 15 } }));

    auto const tint = GlassFrame::TintOf(*theme, WindowState::Inactive, false);
    CHECK(std::abs(tint.opacity - 0.25) < 0.01 && (tint.color == Color { 0, 0, 255, 128 }));
    auto const dark = GlassFrame::TintOf(*theme, WindowState::Active, true);
    CHECK(dark.opacity == 1 && dark.color.b == 64);

    // What a customized scheme keeps
    ConfigFile file;
    theme->WriteTo(file);
    auto const again = Theme::FromConfig(file);
    CHECK(again.HasGlass() && again.GlassColor() == theme->GlassColor() && again.PaddedBorder() == 4);

    // Small windows and those without a skin are no reason to crash.
    std::vector<std::uint32_t> pixels(100 * 100);
    PixelCanvas canvas(pixels.data(), 100, 100, 100);
    for (int const size : { 0, 1, 7, 16, 40 }) {
        for (auto const* any : { &*theme, static_cast<Theme const*>(nullptr) }) {
            Theme const plain;
            auto const& used = any ? *any : plain;
            GlassFrame::DrawBorder(canvas, { 20, 20, size, size }, used, WindowState::Active, false);
            GlassFrame::DrawShadow(canvas, { 20, 20, size, size }, used, WindowState::Active);
            GlassFrame::DrawPane(canvas, { 20, 20, size, size }, used, WindowState::Inactive, 7);
            GlassFrame::DrawTitleLight(canvas, { 20, 20, size, size }, used, WindowState::Active);
            GlassFrame::DrawButton(canvas, { 20, 20, size, size }, used, PixelGlyph::Close, GlassFrame::ButtonPlace::Alone, GlassFrame::ButtonState::Hovered, WindowState::Active);
            GlassFrame::DrawButtonLight(canvas, { 20, 20, size, size }, used, PixelGlyph::Close, GlassFrame::ButtonPlace::Alone, 0.5);
        }
    }
    before.empty() ? ::unsetenv("VITRE_RES_DIR") : ::setenv("VITRE_RES_DIR", before.c_str(), 1);
}

TEST(TitleGradientMatchesWindows)
{
    Theme const theme;
    auto const layout = StylePainter::LayoutWindow(398, 10, 2, theme, false, false);
    Image image(layout.frame.width, layout.frame.height);
    StylePainter::DrawTitleBar(image.canvas, layout, theme, WindowState::Active);
    auto const at = [&](int x) { return image.At(layout.titleBar.x + x, layout.titleBar.y); };
    CHECK(at(0) == 0x0a246a && at(2) == 0x0a246a && at(3) == 0x0b256b);
    CHECK(at(181) == 0x5776ac);
    CHECK(at(361) != 0xa6caf0 && at(362) == 0xa6caf0 && at(397) == 0xa6caf0);
}

TEST(EdgesMatchDrawEdge)
{
    // A scheme in which every color differs.
    Theme theme;
    theme.Set(ColorRole::ButtonLight, Color::FromRgb(0x0a246a));
    auto const both = [&](FrameStyle style) {
        Image image(20, 20);
        StylePainter::DrawFrame(image.canvas, { 0, 0, 20, 20 }, theme, style);
        CHECK(image.Column(10, 0, 3) == image.Row(10, 0, 3));
        CHECK(image.Column(10, 17, 20) == image.Row(10, 17, 20));
        return image.Row(10, 0, 3) + image.Row(10, 17, 20);
    };
    CHECK(both(FrameStyle::SunkenContainer) == "84!!nw");
    CHECK(both(FrameStyle::RaisedContainer) == "nw!!84");
    CHECK(both(FrameStyle::SunkenBox) == "8w!!8w");
    CHECK(both(FrameStyle::SunkenPanel) == "8!!!!w");
    CHECK(both(FrameStyle::RaisedPanel) == "w!!!!8");
    CHECK(both(FrameStyle::Plain) == "#!!!!#");
}

TEST(ButtonsLookLikeThoseOfWindows)
{
    Theme theme;
    theme.Set(ColorRole::ButtonLight, Color::FromRgb(0x0a246a));
    auto const row = [&](ButtonStyle style, ButtonState const& state) {
        Image image(20, 20);
        StylePainter::DrawButton(image.canvas, { 0, 0, 20, 20 }, theme, style, state);
        return image.Row(10, 0, 20);
    };
    CHECK(row(ButtonStyle::Push, {}) == "wn................84");
    CHECK(row(ButtonStyle::Push, { .isDefault = true }) == "#wn..............84#");
    CHECK(row(ButtonStyle::Push, { .pressed = true }) == "#8................8#");
    CHECK(row(ButtonStyle::Scroll, {}) == "nw................84");
    CHECK(row(ButtonStyle::Scroll, { .pressed = true }) == "8..................8");
    CHECK(row(ButtonStyle::Caption, { .pressed = true }) == "48................nw");
    auto const checked = row(ButtonStyle::Caption, { .checked = true });
    CHECK(checked == "48.w.w.w.w.w.w.w.wnw" || checked == "48w.w.w.w.w.w.w.w.nw");
    CHECK(row(ButtonStyle::Tool, {}) == "!!!!!!!!!!!!!!!!!!!!");
    CHECK(row(ButtonStyle::Tool, { .hovered = true }) == "w!!!!!!!!!!!!!!!!!!8");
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
