// SPDX-License-Identifier: BSD-2-Clause
// Windows that move in space, as in Windows Vista, slower than usual. The
// compositor checks each of its pictures meanwhile, see SceneRenderer.
#include "TestHarness.h"

#include "../../Services/WindowServer/Perspective.h"
#include "TestClient.h"

#include <linux/input-event-codes.h>

#include <utility>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Red = 0xaa0000;

int GreenOf(std::uint32_t color) { return int(color >> 8 & 255); }
int RedOf(std::uint32_t color) { return int(color >> 16 & 255); }

// The corners of the frame of 597x406 at 93,93 on a screen of 800x600, filmed
bool AreNear(Quad const& quad, Quad const& filmed, double by)
{
    for (std::size_t i = 0; i < 4; ++i) {
        if (std::abs(quad[i].x - filmed[i].x) > by || std::abs(quad[i].y - filmed[i].y) > by) {
            std::cerr << "corner " << i << " is at " << quad[i].x << ',' << quad[i].y << " and not " << filmed[i].x << ',' << filmed[i].y << '\n';
            return false;
        }
    }
    return true;
}

constexpr Area Frame { 93, 93, 597, 406 };
constexpr Area Screen { 0, 0, 800, 600 };

}

TEST(PerspectiveMapsCorners)
{
    Quad const quad { { { 10, 20 }, { 110, 30 }, { 90, 120 }, { 20, 100 } } };
    Perspective const perspective(quad);
    static constexpr Point corners[] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (std::size_t i = 0; i < 4; ++i) {
        auto const seen = perspective.Map(corners[i].x, corners[i].y);
        CHECK(std::abs(seen.x - quad[i].x) < 1e-6 && std::abs(seen.y - quad[i].y) < 1e-6);
    }
    CHECK(AreNear(perspective.Of(Frame, Frame), quad, 1e-6));
    auto const flat = Perspective(Motion::Flat(Frame)).Of(Frame, { 83, 83, 617, 426 });
    CHECK(AreNear(flat, Motion::Flat({ 83, 83, 617, 426 }), 1e-6));
}

TEST(MotionIsLikeTheOriginal)
{
    auto const open = Motion::Open(Frame, 0.0956); // 78 of 255
    CHECK(std::abs(open.opacity - 78 / 255.0) < 0.01);
    CHECK(AreNear(open.quad, { { { 105, 96 }, { 678.3, 96 }, { 663.9, 476 }, { 119.6, 476 } } }, 1.5));
    CHECK(Motion::Open(Frame, 1).opacity == 1 && AreNear(Motion::Open(Frame, 1).quad, Motion::Flat(Frame), 1e-6));

    auto const close = Motion::Close(Frame, 0.754); // 110 of 255
    CHECK(std::abs(close.opacity - 110 / 255.0) < 0.01);
    CHECK(AreNear(close.quad, { { { 106.3, 103 }, { 670.8, 106.3 }, { 683.6, 494.9 }, { 93.9, 498.2 } } }, 1.5));
    CHECK(AreNear(Motion::Close(Frame, 0).quad, Motion::Flat(Frame), 1e-6));
    // The Run dialog in the corner, whose content was measured: its sides come together
    // as much on the left as on the right, although the screen's middle is elsewhere.
    Area const corner { 10, 335, 423, 230 };
    auto const run = Motion::Open(corner, 0).quad;
    CHECK(std::abs((run[0].x - 10) - (433 - run[1].x)) < 0.01 && std::abs((run[3].x - 10) - (433 - run[2].x)) < 0.01);
    auto const inside = Perspective(run);
    auto const at = [&](double x, double y) { return inside.Map((x - corner.x) / corner.width, (y - corner.y) / corner.height); };
    CHECK(std::abs(at(16, 380).x - 31.4) < 1.5 && std::abs(at(16, 540).x - 41) < 1.5 && std::abs(at(200, 558.5).y - 539.5) < 1.5 && std::abs(at(200, 361).y - 363.5) < 1.5);

    Area const button { 153, 574, 156, 24 };
    auto const away = Motion::Minimize(Frame, button, 0.524); // 99 of 255
    CHECK(std::abs(away.opacity - 99 / 255.0) < 0.01);
    CHECK(AreNear(away.quad, { { { 149.7, 339.8 }, { 450.1, 344.7 }, { 461, 523.5 }, { 151.7, 531.2 } } }, 4));
    CHECK(AreNear(Motion::Minimize(Frame, button, 0).quad, Motion::Flat(Frame), 1e-6));
    CHECK(Motion::Minimize(Frame, button, 1).opacity == 0);
    // Mirrored if the button is on the other side
    double const middle = Frame.Center().x;
    auto const other = Motion::Minimize(Frame, { 2 * middle - 153 - 156, 574, 156, 24 }, 0.524);
    CHECK(std::abs(other.quad[1].x - (2 * middle - away.quad[0].x)) < 1e-6 && std::abs(other.quad[1].y - away.quad[0].y) < 1e-6);

    // Flip 3D
    CHECK(AreNear(Motion::Stack({ 0, 0, 600, 409 }, Screen, 0, 1), { { { 380, 253.7 }, { 653.3, 247.3 }, { 648, 441.7 }, { 388.3, 488.3 } } }, 5));
    CHECK(AreNear(Motion::Stack(Frame, Screen, 3, 0), Motion::Flat(Frame), 1e-6));
}

TEST(WindowsFadeInAndOut)
{
    Client client;
    auto const middle = [&] { return client.Screenshot()->At(640, 360); };
    CHECK(client.WaitFor([&] { return middle() == Desktop; }));
    int const desktop = RedOf(Desktop);
    {
        TestWindow window(client, "Window", Green);
        CHECK(client.WaitFor([&] { int const now = RedOf(middle()); return now > 3 && now < desktop - 3; }));
        CHECK(client.WaitFor([&] { return middle() == Green; }));
    }
    // Its picture is still there, although the program has thrown it away.
    int const now = RedOf(middle());
    CHECK(now < desktop - 3);
    CHECK(client.WaitFor([&] { int const later = RedOf(middle()); return later > 3 && later < desktop - 3; }));
    CHECK(client.WaitFor([&] { return middle() == Desktop; }));
}

TEST(ClosingWindowsStayInFront)
{
    Client client;
    client.StartInput();
    TestWindow below(client, "Below", Green, 800, 570);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    {
        TestWindow window(client, "Window", Red, 300, 200);
        CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Red; }));
    }
    // The other one is active by now, and even if it comes to the front again.
    client.Click(640 - 390, 360, BTN_LEFT);
    CHECK(client.WaitFor([&] { auto const color = client.Screenshot()->At(640, 360); return RedOf(color) > 60 && GreenOf(color) > 5; }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
}

TEST(MinimizedWindowsFlyToTheirButton)
{
    Client client;
    TestPanel panel(client, 40, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, 0x808080);
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 340) == Green && client.Window("Window"); }));
    auto* handle = client.Window("Window")->handle;
    zwlr_foreign_toplevel_handle_v1_set_rectangle(handle, panel.surface, 100, 0, 150, 40);
    zwlr_foreign_toplevel_handle_v1_set_minimized(handle);
    // On the way, where the window never was
    CHECK(client.WaitFor([&] { return RedOf(client.Screenshot()->At(400, 540)) < RedOf(Desktop) - 5; }));
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(400, 540) == Desktop && image->At(640, 340) == Desktop && image->At(200, 660) == Desktop; }));
    zwlr_foreign_toplevel_handle_v1_unset_minimized(handle);
    CHECK(client.WaitFor([&] { return RedOf(client.Screenshot()->At(400, 540)) < RedOf(Desktop) - 5; }));
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(400, 540) == Desktop && image->At(640, 340) == Green; }));
    // It changes its mind halfway.
    zwlr_foreign_toplevel_handle_v1_set_minimized(handle);
    client.Sync();
    ::usleep(300000);
    zwlr_foreign_toplevel_handle_v1_unset_minimized(handle);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 340) == Green; }));
    // To the whole screen and back
    zwlr_foreign_toplevel_handle_v1_set_maximized(handle);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(30, 400) == Green; }));
    zwlr_foreign_toplevel_handle_v1_unset_maximized(handle);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(30, 400) == Desktop && image->At(640, 340) == Green; }));
}

// The button that minimized it was lit when it came back, until the pointer was there.
TEST(MinimizeButtonDoesNotStayLit)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 600);
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 340) == Green && client.Window("Window"); }));
    ::usleep(500000);
    auto const title = [&] {
        auto const image = client.Screenshot();
        std::vector<std::uint32_t> pixels;
        for (int y = 235; y < 265; ++y) {
            for (int x = 640; x < 800; ++x)
                pixels.push_back(image->At(x, y));
        }
        return pixels;
    };
    // Once it has faded in, however slow the computer is
    auto before = title();
    CHECK(client.WaitFor([&] {
        ::usleep(300000);
        auto const last = std::exchange(before, title());
        return last == before;
    }));
    // The first one from the left that lights up
    int button = 0;
    for (int x = 650; x < 790 && !button; x += 6) {
        client.MovePointer(x, 255);
        client.Sync();
        ::usleep(300000);
        if (title() != before)
            button = x + 4;
    }
    CHECK(button > 0);
    client.Click(button, 255, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 340) == Desktop; }));
    client.MovePointer(100, 600);
    zwlr_foreign_toplevel_handle_v1_unset_minimized(client.Window("Window")->handle);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 340) == Green; }));
    CHECK(client.WaitFor([&] { return title() == before; }));
}

// Its translucent parts must not be drawn twice on the way.
TEST(PeekLeavesTheWindowAsItIs)
{
    Client client;
    client.StartInput();
    client.MovePointer(10, 10);
    TestWindow window(client, "Window", Red, 300, 200);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Red && client.Window("Window"); }));
    ::usleep(700000); // until it has opened
    // In the frame at the left
    auto const at = [&] { auto const image = client.Screenshot(); int left = 640; while (left > 0 && image->At(left, 400) == Red) --left; return image->At(left - 3, 400); };
    auto const before = at();
    vitre_shell_v1_peek(client.shell, client.Window("Window")->handle);
    client.Sync();
    auto const isSame = [&](std::uint32_t now) { return std::abs(RedOf(now) - RedOf(before)) <= 4 && std::abs(GreenOf(now) - GreenOf(before)) <= 4; };
    for (int i = 0; i < 12; ++i)
        CHECK(isSame(at()));
    vitre_shell_v1_stop_peek(client.shell);
    client.Sync();
    for (int i = 0; i < 12; ++i)
        CHECK(isSame(at()));
}

// The window that one looks at through the others is closed, and nobody says that this is over.
TEST(PeekEndsWithItsWindow)
{
    Client client;
    client.StartInput();
    client.MovePointer(10, 10);
    TestWindow other(client, "Other", Green, 800, 570);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    {
        TestWindow window(client, "Window", Red, 300, 200);
        CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Red && client.Window("Window"); }));
        vitre_shell_v1_peek(client.shell, client.Window("Window")->handle);
        // The other one is clear by now.
        CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(300, 200) != Green && RedOf(image->At(640, 360)) > 150 && RedOf(image->At(300, 200)) > 40; }));
    }
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(300, 200) == Green && image->At(640, 360) == Green; }));
}

TEST(FlipShowsPicturesOfWindows)
{
    Client client;
    client.StartInput();
    client.MovePointer(10, 10);
    TestWindow first(client, "First", Green, 800, 570);
    TestWindow second(client, "Second", Red, 300, 200);
    auto const isActive = [&](char const* title) { return client.Window(title) && client.Window(title)->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED); };
    CHECK(client.WaitFor([&] { return isActive("Second") && client.Screenshot()->At(640, 360) == Red; }));

    // Three pictures of at most 80x57: the red window, the green one, the desktop
    client.Key(KEY_LEFTALT, true);
    client.Shortcut({ KEY_TAB });
    auto const lies = [&](int index, int part) { return client.Screenshot()->At(640 + (index - 1) * 96, 400 + part) & 0xffffff; };
    CHECK(client.WaitFor([&] { return RedOf(lies(0, -20)) > 150 && GreenOf(lies(0, -20)) < 30; }));
    CHECK(GreenOf(lies(1, -20)) > 150 && RedOf(lies(1, -20)) < 30);
    CHECK(lies(2, -30) == Desktop);
    client.Key(KEY_LEFTALT, false);
    CHECK(client.WaitFor([&] { return isActive("First") && client.Screenshot()->At(640, 400) == Green; }));

    // The last one is the desktop.
    client.Key(KEY_LEFTALT, true);
    client.Shortcut({ KEY_LEFTSHIFT, KEY_TAB });
    client.Key(KEY_LEFTALT, false);
    CHECK(client.WaitFor([&] { return client.Window("First")->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED) && client.Window("Second")->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED); }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Desktop; }));
}

TEST(WindowsStandInLine)
{
    Client client;
    client.StartInput();
    client.MovePointer(10, 10);
    TestWindow first(client, "First", Green, 400, 300);
    TestWindow second(client, "Second", Red, 400, 300);
    auto const isActive = [&](char const* title) { return client.Window(title) && client.Window(title)->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED); };
    CHECK(client.WaitFor([&] { return isActive("Second") && client.Screenshot()->At(640, 360) == Red; }));
    // The shade over the desktop, half black
    auto const isOpen = [&](Buffer const& image) { return std::abs(GreenOf(image.At(1200, 100)) - GreenOf(Desktop) / 2) <= 1; };
    auto const front = Motion::Stack({ 0, 0, 416, 336 }, { 0, 0, 1280, 720 }, 0, 1);
    auto const place = Perspective(front).Map(0.7, 0.6);
    auto const inFront = [&](Buffer const& image) { return image.At(int(place.x), int(place.y)); };

    client.Key(KEY_LEFTMETA, true);
    client.Shortcut({ KEY_TAB });
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isOpen(*image) && RedOf(inFront(*image)) > 160; }));
    CHECK(isActive("Second")); // nothing has changed yet
    client.Shortcut({ KEY_TAB });
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isOpen(*image) && GreenOf(inFront(*image)) > 160 && RedOf(inFront(*image)) < 10; }));
    client.Key(KEY_LEFTMETA, false);
    CHECK(client.WaitFor([&] { return isActive("First") && client.Screenshot()->At(1200, 100) == Desktop; }));
    CHECK(client.Screenshot()->At(640, 360) == Green);

    // Held down, Tab goes on through them.
    client.Key(KEY_LEFTMETA, true);
    client.Key(KEY_TAB, true);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isOpen(*image) && RedOf(inFront(*image)) > 160; }));
    CHECK(client.WaitFor([&] { return GreenOf(inFront(*client.Screenshot())) > 160 && RedOf(inFront(*client.Screenshot())) < 10; }));
    client.Key(KEY_TAB, false);
    client.Shortcut({ KEY_ESC });
    client.Key(KEY_LEFTMETA, false);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(1200, 100) == Desktop && isActive("First"); }));

    // Escape, and a window that closes meanwhile
    client.Key(KEY_LEFTMETA, true);
    client.Shortcut({ KEY_TAB });
    CHECK(client.WaitFor([&] { return isOpen(*client.Screenshot()); }));
    {
        TestWindow third(client, "Third", 0x0000aa, 200, 100);
        client.Sync();
    }
    client.Shortcut({ KEY_TAB });
    client.Shortcut({ KEY_ESC });
    client.Key(KEY_LEFTMETA, false);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(1200, 100) == Desktop && isActive("First"); }));

    // The pointer chooses, too.
    client.Key(KEY_LEFTMETA, true);
    client.Shortcut({ KEY_TAB });
    auto const back = Perspective(Motion::Stack({ 0, 0, 416, 336 }, { 0, 0, 1280, 720 }, 1, 1)).Map(0.2, 0.3);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isOpen(*image) && RedOf(image->At(int(back.x), int(back.y))) > 160; }));
    client.Click(int(back.x), int(back.y), BTN_LEFT);
    client.Key(KEY_LEFTMETA, false);
    CHECK(client.WaitFor([&] { return isActive("Second") && client.Screenshot()->At(1200, 100) == Desktop; }));
}

TEST(PanelsHaveGlassAndThumbnails)
{
    Client client;
    CHECK(client.effects == (VITRE_SHELL_V1_EFFECTS_GLASS | VITRE_SHELL_V1_EFFECTS_THUMBNAILS | VITRE_SHELL_V1_EFFECTS_GLASS_IN_WINDOWS));
    TestPanel panel(client, 60, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, 0, true);
    auto const at = [&](int x, int y) { return client.Screenshot()->At(x, y); };
    CHECK(client.WaitFor([&] { return at(300, 690) == Desktop; }));
    // Only the right part, and only with the next commit
    vitre_shell_v1_set_glass(client.shell, panel.surface, VITRE_SHELL_V1_GLASS_SHELL, 200, 10, 1000, 50, 8, 0);
    client.Sync();
    CHECK(at(300, 690) == Desktop);
    wl_surface_commit(panel.surface);
    // The scheme has blue glass.
    auto const isGlass = [&](std::uint32_t color) { return RedOf(color) < RedOf(Desktop) - 5 && int(color & 255) > int(Desktop & 255) + 5; };
    CHECK(client.WaitFor([&] { return isGlass(at(300, 690)); }));
    CHECK(at(100, 690) == Desktop && at(300, 665) == Desktop);
    CHECK(at(200, 670) == Desktop && at(200, 719) == at(300, 690)); // the upper corners are round

    {
        TestWindow window(client, "Window", Green, 400, 200);
        CHECK(client.WaitFor([&] { return client.Window("Window") && at(640, 340) == Green; }));
        auto* handle = client.Window("Window")->handle;
        vitre_shell_v1_get_toplevel_size(client.shell, handle);
        CHECK(client.WaitFor([&] { return client.lastSize == std::pair(400, 200); }));
        // Also of a window that is minimized by then
        zwlr_foreign_toplevel_handle_v1_set_minimized(handle);
        vitre_shell_v1_show_thumbnail(client.shell, panel.surface, handle, 600, 15, 80, 40);
        wl_surface_commit(panel.surface);
        CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(640, 695) == Green && image->At(640, 340) == Desktop; }));
        CHECK(isGlass(at(560, 695)) && isGlass(at(720, 695)));
        vitre_shell_v1_show_thumbnail(client.shell, panel.surface, nullptr, 0, 0, 0, 0);
        wl_surface_commit(panel.surface);
        CHECK(client.WaitFor([&] { return isGlass(at(640, 695)); }));
        vitre_shell_v1_show_thumbnail(client.shell, panel.surface, handle, 600, 15, 80, 40);
        wl_surface_commit(panel.surface);
        CHECK(client.WaitFor([&] { return at(640, 695) == Green; }));
    }
    // The window is gone, and the last picture of it stays.
    client.Sync();
    CHECK(at(640, 695) == Green);
    vitre_shell_v1_set_glass(client.shell, panel.surface, VITRE_SHELL_V1_GLASS_SHELL, 0, 0, 0, 0, 0, 0);
    vitre_shell_v1_show_thumbnail(client.shell, panel.surface, nullptr, 0, 0, 0, 0);
    wl_surface_commit(panel.surface);
    CHECK(client.WaitFor([&] { return at(640, 695) == Desktop && at(300, 690) == Desktop; }));
}
