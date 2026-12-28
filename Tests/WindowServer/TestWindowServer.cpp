// SPDX-License-Identifier: BSD-2-Clause
// Runs as the session command of a headless WindowServer, which has one
// output of 1280x720 pixels.
#include "TestHarness.h"

#include "TestClient.h"

#include <unistd.h>
#include <csignal>
#include <sys/wait.h>
#include <array>
#include <fstream>
#include <map>
#include <utility>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <linux/input-event-codes.h>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

// Where a lone 300x200 window goes: 308x227 with its frame, centered.
constexpr int X = 490;
constexpr int Y = 269;
constexpr int TitleY = Y - 10;
constexpr int CloseX = X + 300 - 2 - 8;
constexpr int MaximizeX = CloseX - 18;
constexpr int MinimizeX = MaximizeX - 16;

constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Blue = 0x0000aa;

struct CursorShape {
    int hotX { 0 };
    int hotY { 0 };
    int width { 0 };
    std::vector<std::uint32_t> pixels; // premultiplied
};

// The first image of a cursor in the theme that comes with the desktop.
CursorShape ReadCursor(char const* name)
{
    std::ifstream file(std::string(std::getenv("VITRE_RES_DIR")) + "/Icons/Vitre32/cursors/" + name, std::ios::binary);
    std::uint32_t header[7] {};
    file.read(reinterpret_cast<char*>(header), sizeof header); // the position is the last
    file.seekg(header[6]);
    std::uint32_t image[9] {};
    file.read(reinterpret_cast<char*>(image), sizeof image);
    CursorShape shape { int(image[6]), int(image[7]), int(image[4]), std::vector<std::uint32_t>(std::size_t(image[4]) * image[5]) };
    file.read(reinterpret_cast<char*>(shape.pixels.data()), std::streamsize(shape.pixels.size() * 4));
    CHECK(file.good() && !shape.pixels.empty());
    return shape;
}

CursorShape const& Named(char const* name)
{
    static std::map<std::string, CursorShape> cursors;
    if (!cursors.contains(name))
        cursors[name] = ReadCursor(name);
    return cursors[name];
}

bool HasCursor(Client& client, int x, int y, char const* name)
{
    auto const& shape = Named(name);
    auto const image = client.Screenshot(true);
    for (int i = 0; i < int(shape.pixels.size()); ++i) {
        auto const pixel = shape.pixels[std::size_t(i)];
        if (pixel >> 24 == 255 && image->At(x - shape.hotX + i % shape.width, y - shape.hotY + i / shape.width) != (pixel & 0xffffff))
            return false;
    }
    return !shape.pixels.empty();
}

}

TEST(WindowHasTheFrameOfWindows)
{
    Client client;
    TestWindow window(client, "Frame", Green);
    CHECK(window.decorationMode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    CHECK(window.Has(XDG_TOPLEVEL_STATE_ACTIVATED));
    auto const image = client.Screenshot();
    CHECK(image->width == 1280 && image->height == 720);
    CHECK(image->At(X, Y) == Green);
    CHECK(image->At(X + 299, Y + 199) == Green);

    std::uint32_t const left[] = { Desktop, 0xd4d0c8, 0xffffff, 0xd4d0c8, 0xd4d0c8, Green };
    std::uint32_t const right[] = { Green, 0xd4d0c8, 0xd4d0c8, 0x808080, 0x404040, Desktop };
    for (int i = 1; i < 6; ++i) {
        CHECK(image->At(X - 5 + i, Y + 100) == left[i]);
        CHECK(image->At(X + 298 + i, Y + 100) == right[i - 1]);
        CHECK(image->At(X + 100, Y + 198 + i) == right[i - 1]);
    }
    // The titlebar: the gradient at its left end, and the X of the close button.
    CHECK(image->At(X, Y - 20) == 0xd4d0c8);
    CHECK(image->At(X, Y - 19) == 0x0a246a);
    CHECK(image->At(CloseX, TitleY) == 0x000000);
    CHECK(image->At(CloseX - 8, TitleY) == 0xffffff);
}

TEST(ShadowsAreOptional)
{
    Client client;
    TestWindow window(client, "Shadow", Green);
    auto const choose = [&](char const* value) {
        ConfigFile settings;
        settings.Set("Appearance", "Shadows", value);
        CHECK(settings.Save(XdgPaths::SettingsFile()));
        int const before = client.themeChanges;
        vitre_shell_v1_reload_theme(client.shell);
        CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
    };
    choose("false");
    CHECK(client.Screenshot()->At(X - 5, Y + 100) == Desktop);
    choose("true");
    CHECK(client.Screenshot()->At(X - 5, Y + 100) != Desktop);
}

TEST(UndecoratedWindowHasNoFrame)
{
    Client client;
    TestWindow window(client, "Plain", Green, 300, 200, false);
    auto const image = client.Screenshot();
    CHECK(image->At(490, 260) == Green);
    CHECK(image->At(489, 260) == Desktop);
    CHECK(image->At(490, 259) == Desktop);
}

TEST(WindowsMayAskForNoFrame)
{
    Client client;
    TestWindow window(client, "Frameless", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y - 19) == 0x0a246a; }));
    zxdg_toplevel_decoration_v1_set_mode(window.decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    CHECK(client.WaitFor([&] { return window.decorationMode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE; }));
    // Neither a frame nor a shadow is left.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return image->At(X, Y) == Green && image->At(X, Y - 1) == Desktop && image->At(X - 1, Y + 100) == Desktop && image->At(X + 300, Y + 199) == Desktop;
    }));
    // Maximized, it gets the frame's space too, and loses it with the frame.
    xdg_toplevel_set_maximized(window.toplevel);
    CHECK(client.WaitFor([&] { return window.width == 1280 && window.height == 720; }));
    zxdg_toplevel_decoration_v1_set_mode(window.decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    CHECK(client.WaitFor([&] { return window.height < 720; }));
    xdg_toplevel_unset_maximized(window.toplevel);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y - 19) == 0x0a246a; }));
}

TEST(CloseButton)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Close", Green);
    // Moving away before the release cancels the click.
    client.Drag(CloseX, TitleY, CloseX, Y + 50, BTN_LEFT);
    client.Sync();
    CHECK(!window.closed);
    client.Click(CloseX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return window.closed; }));
}

TEST(EndsProgramsThatHang)
{
    pid_t const other = ::fork();
    if (other == 0) {
        Client client;
        TestWindow window(client, "Hangs", Green);
        while (true) {
            client.Sync();
            ::usleep(20000);
        }
    }
    Client client;
    CHECK(client.WaitFor([&] { return client.Window("Hangs"); }));
    auto const check = [&] {
        vitre_shell_v1_check_toplevel(client.shell, client.Window("Hangs")->handle);
        client.Sync();
        ::usleep(100000);
    };
    for (int i = 0; i < 10; ++i)
        check();
    CHECK(client.lastProcess == other);
    CHECK(client.lastResponding);
    ::kill(other, SIGSTOP);
    CHECK(client.WaitFor([&] {
        check();
        return !client.lastResponding;
    }));
    vitre_shell_v1_kill_toplevel(client.shell, client.Window("Hangs")->handle);
    CHECK(client.WaitFor([&] { return client.Window("Hangs") == nullptr; }));
    int status = 0;
    CHECK(::waitpid(other, &status, 0) == other && WIFSIGNALED(status));
}

TEST(HangingProgramSaysSo)
{
    pid_t const other = ::fork();
    if (other == 0) {
        Client client;
        TestWindow window(client, "Stuck", Green);
        while (true) {
            client.Sync();
            ::usleep(20000);
        }
    }
    Client client;
    client.StartInput();
    CHECK(client.WaitFor([&] { return client.Window("Stuck") && client.Screenshot()->At(X, Y) == Green; }));
    ::kill(other, SIGSTOP);
    // Nobody asks before the user does something with it.
    client.Click(X + 100, Y + 100, BTN_LEFT);
    auto const wait = [&](char const* title) {
        for (int i = 0; i < 100 && !client.Window(title); ++i) {
            client.Sync();
            ::usleep(100000);
        }
        return client.Window(title) != nullptr;
    };
    CHECK(wait("Stuck (Not Responding)"));
    // Whoever closes it is asked. Only since Vista does it turn white.
    client.Click(CloseX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.questions == 1; }));
    ::usleep(1700000);
    CHECK(client.Screenshot()->At(X, Y) == Green);
    ::kill(other, SIGCONT);
    CHECK(wait("Stuck"));
    ::kill(other, SIGKILL);
    ::waitpid(other, nullptr, 0);
    CHECK(client.WaitFor([&] { return client.Window("Stuck") == nullptr; }));
}

TEST(ControlAltDelete)
{
    Client client;
    client.StartInput();
    client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTALT, KEY_DELETE });
    CHECK(client.WaitFor([&] { return client.lastShortcut == VITRE_SHELL_V1_SHORTCUT_SECURITY; }));
}

TEST(ControlAltDeleteCannotBeStopped)
{
    Client client;
    client.StartInput();
    auto const works = [&] {
        client.lastShortcut = ~0u;
        client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTALT, KEY_DELETE });
        return client.WaitFor([&] { return client.lastShortcut == VITRE_SHELL_V1_SHORTCUT_SECURITY; });
    };
    TestWindow window(client, "Game", Blue, 500, 400);
    // In full screen
    xdg_toplevel_set_fullscreen(window.toplevel, nullptr);
    client.Sync();
    CHECK(works());
    xdg_toplevel_unset_fullscreen(window.toplevel);
    client.Sync();
    // With other keys held, on the keypad and with the keys at the right
    client.lastShortcut = ~0u;
    client.Shortcut({ KEY_A, KEY_LEFTSHIFT, KEY_RIGHTCTRL, KEY_LEFTALT, KEY_KPDOT });
    CHECK(client.WaitFor([&] { return client.lastShortcut == VITRE_SHELL_V1_SHORTCUT_SECURITY; }));
    // While the menu of a window is open, which gets all other keys
    client.Click(CloseX - 200, TitleY, BTN_RIGHT);
    client.Sync();
    CHECK(works());
    {
        // Something that keeps the keyboard, such as the question for a password
        TestPanel const greedy(client, 60, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE, Green);
        CHECK(works());
    }
    CHECK(works());
}

TEST(DialogsOnlyHaveCloseButton)
{
    Client client;
    client.StartInput();
    TestWindow owner(client, "Owner", Blue, 500, 400);
    TestWindow dialog(client, "Dialog", Green);
    xdg_toplevel_set_parent(dialog.toplevel, owner.toplevel);
    client.Sync();
    client.Click(MaximizeX, TitleY, BTN_LEFT);
    client.Click(MinimizeX, TitleY, BTN_LEFT);
    client.Sync();
    CHECK(!dialog.Has(XDG_TOPLEVEL_STATE_MAXIMIZED));
    auto const at = client.Screenshot()->At(MaximizeX, TitleY - 5);
    CHECK(at != 0xd4d0c8 && at != 0xffffff); // the titlebar's gradient
    CHECK(client.Window("Dialog") && !client.Window("Dialog")->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED));
    client.Click(CloseX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return dialog.closed; }));
}

TEST(FixedSizeWindowsDoNotMaximize)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Fixed", Green);
    xdg_toplevel_set_min_size(window.toplevel, 300, 200);
    xdg_toplevel_set_max_size(window.toplevel, 300, 200);
    wl_surface_commit(window.surface);
    client.Sync();
    // The button is there, but disabled.
    client.Click(MaximizeX, TitleY, BTN_LEFT);
    client.Click(MinimizeX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Window("Fixed")->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED); }));
    CHECK(!window.Has(XDG_TOPLEVEL_STATE_MAXIMIZED));
}

// A maximized window that is dragged gets its old size, but not its old place, and
// its titlebar stays under the pointer all the time.
TEST(MaximizedWindowsCanBePulledLoose)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Loose", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y) == Green; }));
    client.Click(MaximizeX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return window.width == 1280 && client.Screenshot()->At(1200, 400) == Green; }));

    client.MovePointer(960, 8); // at three quarters of its width
    client.Button(BTN_LEFT, true);
    client.MovePointer(963, 10); // only an unsteady hand
    CHECK(window.Has(XDG_TOPLEVEL_STATE_MAXIMIZED));
    for (int i = 1; i <= 20; ++i) {
        client.MovePointer(960 - 10 * i, 8 + 10 * i);
        ::usleep(15000);
        // The content begins below the titlebar.
        if (i > 1 && client.Screenshot()->At(960 - 10 * i, 8 + 10 * i + 20) != Green) {
            std::cerr << "lost it at step " << i << '\n';
            CHECK(false);
        }
    }
    auto const isThere = [&] {
        auto const image = client.Screenshot();
        int const left = 760 - 225;
        return image->At(left + 2, 300) == Green && image->At(left - 12, 300) != Green && image->At(left + 297, 300) == Green && image->At(left + 312, 300) != Green;
    };
    CHECK(client.WaitFor([&] { return window.width == 300 && isThere(); }));
    client.Button(BTN_LEFT, false);
    ::usleep(500000); // longer than any animation
    CHECK(isThere());
}

TEST(MaximizeRespectsPanels)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Maximize", Green);
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    CHECK(panel.width == 1280 && panel.height == 28);

    client.Click(MaximizeX, TitleY, BTN_LEFT);
    // The window waits while its titlebar flies.
    ::usleep(80000);
    client.Sync();
    CHECK(window.width == 300 && !window.Has(XDG_TOPLEVEL_STATE_MAXIMIZED));
    CHECK(client.Screenshot()->At(X, Y + 100) == Green);
    CHECK(client.WaitFor([&] { return window.width == 1280 && window.height == 720 - 28 - 19; }));
    CHECK(window.Has(XDG_TOPLEVEL_STATE_MAXIMIZED));
    client.Sync();
    auto image = client.Screenshot();
    CHECK(image->At(0, 20) == Green);
    CHECK(image->At(1279, 691) == Green);
    CHECK(image->At(0, 692) == Blue);

    // A double click on the titlebar restores it.
    client.time += 1000;
    client.MovePointer(600, 10);
    for (bool down : { true, false, true, false })
        client.Button(BTN_LEFT, down);
    CHECK(client.WaitFor([&] { return window.width == 300 && !window.Has(XDG_TOPLEVEL_STATE_MAXIMIZED); }));
    client.Sync();
    image = client.Screenshot();
    CHECK(image->At(X, Y) == Green);
    CHECK(image->At(X - 1, Y) == 0xd4d0c8);
}

TEST(FullscreenCoversEverything)
{
    Client client;
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    TestWindow window(client, "Fullscreen", Green);
    xdg_toplevel_set_fullscreen(window.toplevel, nullptr);
    CHECK(client.WaitFor([&] { return window.width == 1280 && window.height == 720; }));
    client.Sync();
    auto const image = client.Screenshot();
    CHECK(image->At(0, 0) == Green);
    CHECK(image->At(1279, 719) == Green);
    xdg_toplevel_unset_fullscreen(window.toplevel);
    CHECK(client.WaitFor([&] { return window.width == 300; }));
}

// The start menu can be used from any program, with the taskbar below it.
TEST(MenuShowsTheTaskbarInFullscreen)
{
    Client client;
    client.StartInput();
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND, Blue);
    TestWindow game(client, "Game", Green);
    xdg_toplevel_set_fullscreen(game.toplevel, nullptr);
    CHECK(client.WaitFor([&] { return game.width == 1280 && client.Screenshot()->At(600, 710) == Green; }));
    client.Shortcut({ KEY_LEFTMETA });
    CHECK(client.WaitFor([&] { return client.menuRequests == 1 && client.Screenshot()->At(600, 710) == Blue; }));
    CHECK(client.Screenshot()->At(640, 360) == Green);
    client.Click(640, 360, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(600, 710) == Green; }));
}

// As in Windows: a game stays in front until the user turns to something else,
// and never hides its own questions or what is always on top.
TEST(FullscreenLetsOthersThrough)
{
    Client client;
    client.StartInput();
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    TestWindow other(client, "Other", 0x00aaaa);
    TestWindow game(client, "Game", Green);
    xdg_toplevel_set_fullscreen(game.toplevel, nullptr);
    CHECK(client.WaitFor([&] { return game.width == 1280 && client.Screenshot()->At(600, 710) == Green; }));
    {
        TestWindow question(client, "Save changes?", 0xaa00aa);
        xdg_toplevel_set_parent(question.toplevel, game.toplevel);
        CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == 0xaa00aa; }));
        // Together with it, the game still covers the panel once it is known to be its.
        zwlr_foreign_toplevel_handle_v1_activate(client.Window("Save changes?")->handle, client.seat);
        CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(600, 710) == Green && image->At(640, 360) == 0xaa00aa; }));
    }
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));

    zwlr_foreign_toplevel_handle_v1_activate(client.Window("Other")->handle, client.seat);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(640, 360) == 0x00aaaa && image->At(600, 710) == Blue; }));
    zwlr_foreign_toplevel_handle_v1_activate(client.Window("Game")->handle, client.seat);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(640, 360) == Green && image->At(600, 710) == Green; }));

    // Always on top is also above the one in full screen that has the focus.
    zwlr_foreign_toplevel_handle_v1_activate(client.Window("Other")->handle, client.seat);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == 0x00aaaa; }));
    client.Click(X + 150, TitleY - 14, BTN_RIGHT);
    for (int i = 0; i < 4; ++i)
        client.Shortcut({ KEY_DOWN });
    client.Shortcut({ KEY_ENTER });
    client.Click(100, 100, BTN_LEFT); // into the game
    CHECK(client.WaitFor([&] { return client.keyboardSurface == game.surface; }));
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(640, 360) == 0x00aaaa && image->At(600, 710) == Green; }));
}

TEST(DragMovesWindow)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Move", Green);
    client.Drag(X + 100, TitleY, X + 30, TitleY + 120, BTN_LEFT);
    auto const image = client.Screenshot();
    CHECK(image->At(X - 70, Y + 120) == Green);
    CHECK(image->At(X - 71, Y + 120) == 0xd4d0c8);
    CHECK(image->At(X + 280, Y + 100) == Desktop);
}

TEST(DraggingShowsGeometry)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Geometry", 0xffffff);
    // Windows doesn't, so it is off by default.
    ConfigFile settings;
    settings.Set("Appearance", "ShowGeometry", "OnMoveAndResize");
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
    // The middle of the window with its frame, which is 308x227 pixels large
    // and begins at 486,246. The label looks like a tooltip.
    constexpr int CenterX = 486 + 154;
    constexpr int CenterY = 246 + 113;
    auto const isShown = [&](int dx, int dy) {
        auto const image = client.Screenshot();
        int count = 0;
        for (int y = -5; y <= 5; ++y) {
            for (int x = -20; x < 20; ++x)
                count += image->At(CenterX + dx + x, CenterY + dy + y) == 0xffffe1;
        }
        return count > 200;
    };
    CHECK(!isShown(0, 0));
    client.MovePointer(X + 100, TitleY);
    client.Button(BTN_LEFT, true);
    CHECK(isShown(0, 0));
    client.MovePointer(X + 60, TitleY + 50);
    CHECK(isShown(-40, 50));
    client.Button(BTN_LEFT, false);
    CHECK(!isShown(-40, 50));

    // Also while resizing, where it stays in the middle.
    client.MovePointer(X - 40 + 302, Y + 50 + 202);
    client.Button(BTN_LEFT, true);
    client.MovePointer(X - 40 + 322, Y + 50 + 222);
    CHECK(client.WaitFor([&] { return window.width == 320 && isShown(-30, 60); }));
    client.Button(BTN_LEFT, false);
    CHECK(client.WaitFor([&] { return !isShown(-30, 60); }));
}

TEST(DragResizesWindow)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Resize", Green);
    client.Drag(X + 302, Y + 202, X + 352, Y + 232, BTN_LEFT);
    CHECK(client.WaitFor([&] { return window.width == 350 && window.height == 230; }));

    // At the top left, the bottom right corner stays where it is.
    client.Drag(X - 3, Y - 23, X + 47, Y - 3, BTN_LEFT);
    CHECK(client.WaitFor([&] { return window.width == 300 && window.height == 210 && !window.Has(XDG_TOPLEVEL_STATE_RESIZING); }));
    client.Sync();
    auto const image = client.Screenshot();
    CHECK(image->At(X + 349, Y + 229) == Green);
    CHECK(image->At(X + 350, Y + 229) == 0xd4d0c8);
    CHECK(image->At(X + 50, Y + 20) == Green);
    CHECK(image->At(X + 49, Y + 20) == 0xd4d0c8);
}

TEST(MinimizeAndTaskbarActivation)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Minimize", Green);
    CHECK(client.WaitFor([&] { return client.Window("Minimize") != nullptr; }));
    auto* foreign = client.Window("Minimize");
    CHECK(client.WaitFor([&] { return foreign->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED); }));

    client.Click(MinimizeX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return foreign->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED); }));
    CHECK(client.Screenshot()->At(X, Y) == Desktop);

    zwlr_foreign_toplevel_handle_v1_activate(foreign->handle, client.seat);
    CHECK(client.WaitFor([&] { return !foreign->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED) && foreign->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED); }));
    CHECK(client.Screenshot()->At(X, Y) == Green);
}

TEST(LaterTaskbarsKeepTheOrder)
{
    Client client;
    TestWindow first(client, "First", Green);
    TestWindow second(client, "Second", Blue);
    Client taskbar;
    CHECK(taskbar.WaitFor([&] { return taskbar.foreign.size() == 2 && !taskbar.foreign[1]->title.empty(); }));
    CHECK(taskbar.foreign[0]->title == "First" && taskbar.foreign[1]->title == "Second");
}

TEST(PointerReachesClient)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Pointer", Green);
    client.MovePointer(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return client.pointerSurface == window.surface; }));
    CHECK(client.pointerX == 40 && client.pointerY == 30);
    client.Click(X + 40, Y + 30, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.clicks == 1; }));
    client.MovePointer(X + 40, TitleY);
    CHECK(client.WaitFor([&] { return client.pointerSurface == nullptr; }));
}

TEST(KeyboardFocusAndShortcuts)
{
    Client client;
    client.StartInput();
    TestWindow first(client, "First", Green);
    TestWindow second(client, "Second", Blue);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == second.surface; }));
    client.Shortcut({ KEY_A });
    CHECK(client.WaitFor([&] { return client.keys == std::vector<std::uint32_t> { KEY_A }; }));

    client.Shortcut({ KEY_LEFTALT, KEY_TAB });
    CHECK(client.WaitFor([&] { return client.keyboardSurface == first.surface; }));
    CHECK(client.WaitFor([&] { return first.Has(XDG_TOPLEVEL_STATE_ACTIVATED) && !second.Has(XDG_TOPLEVEL_STATE_ACTIVATED); }));
    // The client saw Alt, but not the Tab.
    CHECK(std::find(client.keys.begin(), client.keys.end(), std::uint32_t(KEY_TAB)) == client.keys.end());

    client.Shortcut({ KEY_LEFTALT, KEY_F4 });
    CHECK(client.WaitFor([&] { return first.closed; }));
    CHECK(!second.closed);

    client.Shortcut({ KEY_LEFTMETA, KEY_RIGHT });
    CHECK(client.WaitFor([&] { return first.width == 640 - 8 && first.height == 720 - 27; }));
}

TEST(WindowSwitcher)
{
    Client client;
    client.StartInput();
    TestWindow first(client, "First", Green);
    TestWindow second(client, "Second", Blue);
    TestWindow third(client, "Third", Green);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == third.surface; }));
    // The middle of the screen shows the last window, or the switcher over it.
    // It has a frame in the selection's color around the second of the icons.
    auto const selected = [&] {
        auto const image = client.Screenshot();
        for (int x = 480; x < 800; ++x) {
            if (image->At(x, 360 - 14) == 0x0a246a)
                return x;
        }
        return -1;
    };
    CHECK(selected() == -1);
    client.Key(KEY_LEFTALT, true);
    client.Shortcut({ KEY_TAB });
    int const at = selected();
    CHECK(at > 0);
    // Nothing has changed yet, and other keys do nothing.
    CHECK(client.keyboardSurface == third.surface);
    client.Shortcut({ KEY_F4 });
    client.Sync();
    CHECK(!first.closed && !second.closed && !third.closed);
    client.Shortcut({ KEY_TAB });
    CHECK(selected() == at + 43);
    client.Shortcut({ KEY_LEFTSHIFT, KEY_TAB });
    CHECK(selected() == at);
    client.Shortcut({ KEY_TAB });
    client.Key(KEY_LEFTALT, false);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == first.surface; }));
    CHECK(selected() == -1);

    // Escape keeps the window, and only the order of use counts next time.
    client.Key(KEY_LEFTALT, true);
    client.Shortcut({ KEY_TAB });
    client.Shortcut({ KEY_ESC });
    CHECK(selected() == -1);
    client.Key(KEY_LEFTALT, false);
    client.Sync();
    CHECK(client.keyboardSurface == first.surface);

    // It brings minimized windows back.
    xdg_toplevel_set_minimized(third.toplevel);
    client.Sync();
    client.Shortcut({ KEY_LEFTALT, KEY_TAB });
    CHECK(client.WaitFor([&] { return client.keyboardSurface == third.surface; }));

    // One of the windows goes away while it is open.
    client.Key(KEY_LEFTALT, true);
    client.Shortcut({ KEY_TAB });
    {
        TestWindow late(client, "Late", Blue);
    }
    wl_surface_attach(first.surface, nullptr, 0, 0);
    wl_surface_commit(first.surface);
    client.Sync();
    client.Key(KEY_LEFTALT, false);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == second.surface; }));
}

// Electron crashes if it hears of modifiers before it knows the layout.
TEST(LayoutIsKnownWithoutKeyboard)
{
    Client client;
    static std::uint32_t size;
    size = 0;
    static wl_keyboard_listener const listener = {
        .keymap = [](void*, wl_keyboard*, std::uint32_t, int fd, std::uint32_t bytes) { ::close(fd); size = bytes; },
        .enter = [](void*, wl_keyboard*, std::uint32_t, wl_surface*, wl_array*) {},
        .leave = [](void*, wl_keyboard*, std::uint32_t, wl_surface*) {},
        .key = [](void*, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {},
        .modifiers = [](void*, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) { CHECK(size > 0); },
        .repeat_info = [](void*, wl_keyboard*, std::int32_t, std::int32_t) {},
    };
    wl_keyboard_add_listener(wl_seat_get_keyboard(client.seat), &listener, nullptr);
    TestWindow window(client, "No Keyboard", Green);
    CHECK(size > 0);
}

TEST(ClosingFocusesPreviousWindow)
{
    Client client;
    client.StartInput();
    TestWindow first(client, "First", Green);
    {
        TestWindow second(client, "Second", Blue);
        CHECK(client.WaitFor([&] { return client.keyboardSurface == second.surface; }));
    }
    CHECK(client.WaitFor([&] { return client.keyboardSurface == first.surface; }));
}

TEST(ExclusivePanelKeepsKeyboard)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Window", Green);
    {
        TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE, Blue);
        CHECK(client.WaitFor([&] { return client.keyboardSurface == panel.surface; }));
        client.Click(X + 10, Y + 10, BTN_LEFT);
        client.Sync();
        CHECK(client.keyboardSurface == panel.surface);
    }
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
}

TEST(SuperKeyAsksForSystemMenu)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Window", Green);
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND, Blue);
    client.Shortcut({ KEY_LEFTMETA, KEY_UP }); // a shortcut, not Super alone
    client.Sync();
    CHECK(client.menuRequests == 0);
    client.Shortcut({ KEY_LEFTMETA });
    CHECK(client.WaitFor([&] { return client.menuRequests == 1 && client.keyboardSurface == panel.surface; }));
}

TEST(Workspaces)
{
    Client client;
    client.StartInput();
    CHECK(client.workspaceCount == 1); // unless the user wants more
    ConfigFile settings;
    settings.Set("Workspaces", "Rows", "2");
    settings.Set("Workspaces", "Columns", "2");
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.workspaceCount == 4; }));
    CHECK(client.workspace == 0);
    TestWindow window(client, "Workspace", Green);

    vitre_shell_v1_switch_workspace(client.shell, 1);
    CHECK(client.WaitFor([&] { return client.workspace == 1; }));
    CHECK(client.Screenshot()->At(X, Y) == Desktop);
    CHECK(client.WaitFor([&] { return !window.Has(XDG_TOPLEVEL_STATE_ACTIVATED); }));

    auto* foreign = client.Window("Workspace");
    CHECK(foreign);
    if (foreign)
        vitre_shell_v1_set_toplevel_workspace(client.shell, foreign->handle, 1);
    client.Sync();
    CHECK(client.Screenshot()->At(X, Y) == Green);

    // There is no workspace 99, and the shortcut goes back around to the first.
    vitre_shell_v1_switch_workspace(client.shell, 99);
    client.Sync();
    CHECK(client.workspace == 1);
    client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTALT, KEY_LEFT });
    CHECK(client.WaitFor([&] { return client.workspace == 0; }));
}

TEST(AlwaysOnTopAndMoveFromMenu)
{
    Client client;
    client.StartInput();
    TestWindow low(client, "Low", Green);
    TestWindow high(client, "High", Blue, 200, 100);
    // Its menu is Minimize, Maximize, Move, Always on Top.
    auto const choose = [&](int steps) {
        client.Click(X + 150, Y + 50 - 10, BTN_RIGHT);
        for (int i = 0; i < steps; ++i)
            client.Shortcut({ KEY_DOWN });
        client.Shortcut({ KEY_ENTER });
        client.Sync();
    };
    int const x = X + 60;
    int const y = Y + 70;
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(x, y) == Blue; }));
    choose(4);
    client.Click(X + 5, Y + 190, BTN_LEFT); // the lower window comes to the front
    CHECK(client.WaitFor([&] { return client.keyboardSurface == low.surface; }));
    CHECK(client.Screenshot()->At(x, y) == Blue);
    choose(4);
    client.Click(X + 5, Y + 190, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(x, y) == Green; }));

    // Moving follows the pointer without a button, until a click.
    client.Shortcut({ KEY_LEFTALT, KEY_TAB });
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(x, y) == Blue; }));
    choose(1);
    client.MovePointer(200, 100);
    client.Sync();
    auto const image = client.Screenshot();
    CHECK(image->At(120, 130) == Blue);
    CHECK(image->At(x, y) == Green);
    client.Click(200, 100, BTN_LEFT);
    client.MovePointer(600, 600);
    client.Sync();
    CHECK(client.Screenshot()->At(200, 150) == Blue);
    CHECK(!high.closed && !low.closed);
}

TEST(DialogsOfWindowsOnTop)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Window", Green);
    client.Click(X + 150, TitleY, BTN_RIGHT);
    for (int i = 0; i < 4; ++i)
        client.Shortcut({ KEY_DOWN });
    client.Shortcut({ KEY_ENTER });
    client.Sync();
    TestWindow dialog(client, "Dialog", Blue, 100, 50);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == dialog.surface; }));
    CHECK(client.Screenshot()->At(640, 360) == Green); // any other window is below
    xdg_toplevel_set_parent(dialog.toplevel, window.toplevel);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Blue; }));
}

TEST(WindowMenu)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Menu", Green);
    client.Click(X + 150, TitleY, BTN_RIGHT);
    int const left = X + 150;
    int const top = TitleY;
    // It fades in, and is half transparent on the way.
    CHECK(client.WaitFor([&] {
        auto const color = client.Screenshot()->At(left + 1, top + 25);
        return color != Green && color != 0xffffff;
    }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(left + 1, top + 5) == 0xffffff; }));
    auto const image = client.Screenshot();
    CHECK(image->At(left, top + 5) == 0xd4d0c8);
    CHECK(image->At(left + 1, top + 5) == 0xffffff);
    CHECK(image->At(left + 2, top + 50) == 0xd4d0c8);

    // A click elsewhere only closes the menu, at once.
    client.Click(20, 20, BTN_LEFT);
    client.Sync();
    CHECK(client.Screenshot()->At(left + 1, top + 5) != 0xffffff);
    CHECK(client.Screenshot()->At(left + 1, top + 50) == Green);
    CHECK(!window.closed);

    // By keyboard, the last item is Close.
    client.Click(X + 150, TitleY, BTN_RIGHT);
    client.Shortcut({ KEY_UP });
    auto const isSelected = [&](Buffer const& picture, int y) { return picture.At(left + 5, y) == 0x0a246a; };
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(left + 1, top + 5) == 0xffffff; }));
    int item = top;
    auto const open = client.Screenshot();
    while (item < 700 && !isSelected(*open, item))
        ++item;
    CHECK(item < 700);
    client.Shortcut({ KEY_ENTER });
    // The item stays where it was for a moment, and nothing else does.
    auto const fading = client.Screenshot();
    CHECK(fading->At(left + 5, item + 2) != 0xd4d0c8 && fading->At(left + 5, item + 2) != Green);
    CHECK(fading->At(left + 5, item - 8) == Green);
    CHECK(client.WaitFor([&] { return window.closed; }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(left + 5, item + 2) == Green; }));
}

// The thumb of a slider must learn where the pointer goes, and that the button
// was released.
TEST(HeldButtonKeepsPanel)
{
    Client client;
    client.StartInput();
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    client.MovePointer(100, 700);
    CHECK(client.WaitFor([&] { return client.pointerSurface == panel.surface; }));
    client.Button(BTN_LEFT, true);
    client.MovePointer(130, 500);
    CHECK(client.WaitFor([&] { return client.pointerX == 130 && client.pointerY == 500 - 692; }));
    CHECK(client.pointerSurface == panel.surface);
    client.Button(BTN_LEFT, false);
    client.MovePointer(131, 500);
    CHECK(client.WaitFor([&] { return client.pointerSurface == nullptr; }));
}

namespace {

// What a game does while the camera turns.
struct Lock {
    Lock(Client& c, wl_surface* surface)
        : client(c)
        , relative(zwp_relative_pointer_manager_v1_get_relative_pointer(c.relativeManager, c.seatPointer))
        , locked(zwp_pointer_constraints_v1_lock_pointer(c.constraints, surface, c.seatPointer, nullptr, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT))
    {
        static zwp_relative_pointer_v1_listener const relativeListener = {
            .relative_motion = [](void* data, zwp_relative_pointer_v1*, std::uint32_t, std::uint32_t, wl_fixed_t dx, wl_fixed_t, wl_fixed_t, wl_fixed_t) {
                static_cast<Lock*>(data)->moved += wl_fixed_to_double(dx);
            },
        };
        static zwp_locked_pointer_v1_listener const lockListener = {
            .locked = [](void* data, zwp_locked_pointer_v1*) { static_cast<Lock*>(data)->isLocked = true; },
            .unlocked = [](void* data, zwp_locked_pointer_v1*) { static_cast<Lock*>(data)->isLocked = false; },
        };
        zwp_relative_pointer_v1_add_listener(relative, &relativeListener, this);
        zwp_locked_pointer_v1_add_listener(locked, &lockListener, this);
        client.Sync();
    }
    void Unlock()
    {
        if (locked)
            zwp_locked_pointer_v1_destroy(std::exchange(locked, nullptr));
        client.Sync();
    }
    ~Lock()
    {
        Unlock();
        zwp_relative_pointer_v1_destroy(relative);
        client.Sync();
    }
    Lock(Lock const&) = delete;
    Lock& operator=(Lock const&) = delete;

    Client& client;
    zwp_relative_pointer_v1* relative;
    zwp_locked_pointer_v1* locked;
    double moved { 0 };
    bool isLocked { false };
};

}

TEST(GamesLockThePointer)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Game", Green);
    client.MovePointer(X + 40, Y + 30);
    client.Button(BTN_RIGHT, true);
    Lock lock(client, window.surface);
    CHECK(client.WaitFor([&] { return lock.isLocked; }));
    // Far more than there is space on the screen.
    for (int i = 0; i < 40; ++i)
        client.MovePointerBy(50, 0);
    CHECK(client.WaitFor([&] { return lock.moved == 2000; }));
    CHECK(client.pointerX == 40 && client.pointerY == 30);
    client.Button(BTN_RIGHT, false);

    // The program says where its own pointer was.
    zwp_locked_pointer_v1_set_cursor_position_hint(lock.locked, wl_fixed_from_int(100), wl_fixed_from_int(60));
    wl_surface_commit(window.surface);
    lock.Unlock();
    client.MovePointerBy(1, 0);
    CHECK(client.WaitFor([&] { return client.pointerX == 101 && client.pointerY == 60; }));
}

TEST(OnlyTheActiveWindowLocksThePointer)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Game", Green);
    client.MovePointer(20, 20);
    Lock lock(client, window.surface);
    CHECK(!lock.isLocked); // the pointer is elsewhere
    client.MovePointer(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return lock.isLocked; }));
    {
        TestPanel menu(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE, Blue);
        CHECK(client.WaitFor([&] { return !lock.isLocked; }));
        client.MovePointerBy(5, 0);
        CHECK(client.WaitFor([&] { return client.pointerX == 45; }));
    }
    CHECK(client.WaitFor([&] { return lock.isLocked; }));
}

TEST(WindowsConfineThePointer)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Game", Green);
    client.MovePointer(X + 40, Y + 30);
    auto* confined = zwp_pointer_constraints_v1_confine_pointer(client.constraints, window.surface, client.seatPointer, nullptr, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
    client.Sync();
    client.MovePointerBy(1000, 10);
    CHECK(client.WaitFor([&] { return client.pointerX > 298 && client.pointerX < 300 && client.pointerSurface == window.surface; }));
    client.MovePointer(5, 5); // a tablet, or a nested session
    CHECK(client.WaitFor([&] { return client.pointerX < 1 && client.pointerY < 1; }));
    zwp_confined_pointer_v1_destroy(confined);
    client.MovePointer(5, 5);
    CHECK(client.WaitFor([&] { return client.pointerSurface == nullptr; }));
}

TEST(ShortcutsOfTheShell)
{
    Client client;
    client.StartInput();
    for (auto const& [key, shortcut] : { std::pair { KEY_R, 0 }, { KEY_E, 1 }, { KEY_F, 2 } }) {
        client.Shortcut({ KEY_LEFTMETA, std::uint32_t(key) });
        CHECK(client.WaitFor([&] { return client.lastShortcut == shortcut; }));
    }
    CHECK(client.menuRequests == 0);
}

TEST(LeftHandedMouse)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Left", Green);
    ConfigFile settings;
    settings.Set("Mouse", "LeftHanded", "true");
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
    client.Click(CloseX, TitleY, BTN_LEFT);
    client.Shortcut({ KEY_ESC }); // the menu
    client.Sync();
    CHECK(!window.closed);
    client.Click(CloseX, TitleY, BTN_RIGHT);
    CHECK(client.WaitFor([&] { return window.closed; }));
    int const swapped = client.themeChanges;
    CHECK(ConfigFile {}.Save(XdgPaths::SettingsFile()));
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > swapped; }));
}

namespace {

// Changes the settings and waits until they apply.
void Apply(Client& client, std::vector<std::array<char const*, 3>> const& values)
{
    ConfigFile settings;
    for (auto const& [section, key, value] : values)
        settings.Set(section, key, value);
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
}

}

TEST(ClickLock)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Lock", Green);
    Apply(client, { { "Mouse", "ClickLock", "true" }, { "Mouse", "ClickLockTime", "200" } });
    auto const isAt = [&](int x) { return client.Screenshot()->At(x, Y + 20) == Green; };
    CHECK(client.WaitFor([&] { return isAt(X + 20); }));
    // A short press is only a click.
    client.MovePointer(X + 60, TitleY);
    client.Button(BTN_LEFT, true);
    client.Button(BTN_LEFT, false);
    client.MovePointer(X + 60 + 200, TitleY);
    CHECK(isAt(X + 20));
    client.time += 1000;
    // A long one holds the title until the next click.
    client.MovePointer(X + 60, TitleY);
    client.Button(BTN_LEFT, true);
    client.time += 400;
    client.Button(BTN_LEFT, false);
    client.MovePointer(X + 60 + 200, TitleY);
    client.Button(BTN_LEFT, true);
    client.Button(BTN_LEFT, false);
    CHECK(client.WaitFor([&] { return !isAt(X + 20) && isAt(X + 220); }));
    client.MovePointer(X + 60, TitleY);
    client.Sync();
    CHECK(isAt(X + 220));
    Apply(client, {});
}

TEST(StickyKeys)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Sticky", Green);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
    auto const tap = [&](std::uint32_t key) {
        client.PlainKey(key, true);
        client.PlainKey(key, false);
    };
    tap(KEY_LEFTSHIFT);
    client.Sync();
    CHECK(client.latched == 0); // only when it is wanted
    Apply(client, { { "Accessibility", "StickyKeys", "true" } });
    tap(KEY_LEFTSHIFT);
    CHECK(client.WaitFor([&] { return client.latched == 1; }));
    client.keys.clear();
    client.PlainKey(KEY_A, true);
    CHECK(client.WaitFor([&] { return client.keys.size() == 1; }));
    CHECK(client.latched == 1);
    client.PlainKey(KEY_A, false);
    CHECK(client.WaitFor([&] { return client.latched == 0; }));
    // Twice: until it is pressed again
    tap(KEY_LEFTCTRL);
    tap(KEY_LEFTCTRL);
    tap(KEY_A);
    client.Sync();
    CHECK(client.latched == 4);
    tap(KEY_LEFTCTRL);
    CHECK(client.WaitFor([&] { return client.latched == 0; }));
    // Our own shortcuts work, too.
    tap(KEY_LEFTMETA);
    tap(KEY_R);
    CHECK(client.WaitFor([&] { return client.lastShortcut == 0; }));
    // Held together with another key, it is no longer alone.
    client.PlainKey(KEY_LEFTSHIFT, true);
    tap(KEY_A);
    client.PlainKey(KEY_LEFTSHIFT, false);
    client.Sync();
    CHECK(client.latched == 0);
    Apply(client, {});
}

TEST(BounceKeys)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Bounce", Green);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
    Apply(client, { { "Accessibility", "BounceTime", "300" } });
    client.keys.clear();
    for (int i = 0; i < 3; ++i) { // 20 ms apart
        client.PlainKey(KEY_A, true);
        client.PlainKey(KEY_A, false);
    }
    client.PlainKey(KEY_B, true);
    client.PlainKey(KEY_B, false);
    CHECK(client.WaitFor([&] { return client.keys == std::vector<std::uint32_t> { KEY_A, KEY_B }; }));
    client.time += 1000;
    client.PlainKey(KEY_A, true);
    client.PlainKey(KEY_A, false);
    CHECK(client.WaitFor([&] { return client.keys.size() == 3; }));
    Apply(client, {});
}

TEST(MouseKeys)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Mouse", Green);
    client.MovePointer(X + 100, Y + 100);
    CHECK(client.WaitFor([&] { return client.pointerSurface == window.surface; }));
    Apply(client, { { "Accessibility", "MouseKeys", "true" } });
    double const x = client.pointerX;
    double const y = client.pointerY;
    int const clicks = client.clicks;
    client.keys.clear();
    // Without Num Lock, they are keys like all others.
    client.PlainKey(KEY_KP6, true);
    client.PlainKey(KEY_KP6, false);
    CHECK(client.WaitFor([&] { return client.keys.size() == 1; }));
    zwp_virtual_keyboard_v1_modifiers(client.keyboard, 0, 0, 16, 0);
    client.PlainKey(KEY_KP6, true);
    client.PlainKey(KEY_KP6, false);
    CHECK(client.WaitFor([&] { return client.pointerX == x + 1; }));
    client.PlainKey(KEY_KP2, true);
    CHECK(client.WaitFor([&] { return client.pointerY > y + 10; }));
    client.PlainKey(KEY_KP2, false);
    CHECK(client.pointerX == x + 1);
    client.PlainKey(KEY_KP5, true);
    client.PlainKey(KEY_KP5, false);
    CHECK(client.WaitFor([&] { return client.clicks == clicks + 1; }));
    CHECK(client.keys.size() == 1);
    zwp_virtual_keyboard_v1_modifiers(client.keyboard, 0, 0, 0, 0);
    Apply(client, {});
}

// Seconds instead of minutes, see Tests/CMakeLists.txt.
TEST(ScreensTurnOff)
{
    Client client;
    client.StartInput();
    CHECK(client.Screenshot()->At(5, 5) != 0);
    Apply(client, { { "Power", "ScreenOff", "1" } });
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) == 0; }));
    client.MovePointer(100, 100);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) != 0; }));
    // It begins again.
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) == 0; }));
    client.Shortcut({ KEY_A });
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) != 0; }));
    // Other times on a battery
    Apply(client, { { "Power", "ScreenOff", "0" }, { "Power", "ScreenOffBattery", "1" } });
    usleep(1500 * 1000);
    client.Sync();
    CHECK(client.Screenshot()->At(5, 5) != 0);
    vitre_shell_v1_set_power_source(client.shell, 1);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) == 0; }));
    vitre_shell_v1_set_power_source(client.shell, 0);
    client.MovePointer(120, 100);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(5, 5) != 0; }));
    Apply(client, {});
}

// A video keeps the screens on, but only as long as somebody can see it.
TEST(WhatIsSeenKeepsTheScreensOn)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Video", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 5, Y + 50) == Green; }));
    auto* inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(client.idleInhibit, window.surface);
    Apply(client, { { "Power", "ScreenOff", "1" } });
    auto const isOn = [&] { return client.Screenshot()->At(5, 5) != 0; };
    usleep(1800 * 1000);
    client.Sync();
    CHECK(isOn());
    xdg_toplevel_set_minimized(window.toplevel);
    CHECK(client.WaitFor([&] { return !isOn(); }));
    zwp_idle_inhibitor_v1_destroy(inhibitor);
    client.MovePointer(100, 100);
    CHECK(client.WaitFor(isOn));
    // What the taskbar has been asked for through the message bus
    vitre_shell_v1_keep_awake(client.shell, 1);
    client.Sync();
    usleep(1800 * 1000);
    client.Sync();
    CHECK(isOn());
    vitre_shell_v1_keep_awake(client.shell, 0);
    CHECK(client.WaitFor([&] { return !isOn(); }));
    client.MovePointer(120, 100);
    CHECK(client.WaitFor(isOn));
    Apply(client, {});
}

TEST(EndsWithAnEmptyDesktop)
{
    Client client;
    TestWindow window(client, "Window", Green);
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(600, 710) == Blue; }));
    vitre_shell_v1_set_ending(client.shell, VITRE_SHELL_V1_ENDING_HIDDEN);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(600, 710) == Desktop && image->At(X + 5, Y + 50) == Desktop; }));
    // The system refused to turn off.
    vitre_shell_v1_set_ending(client.shell, VITRE_SHELL_V1_ENDING_NONE);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(600, 710) == Blue && image->At(X + 5, Y + 50) == Green; }));
}

TEST(SnapsWindowsToTheEdges)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Snap", Green);
    auto const drag = [&](int x, int y) {
        client.time += 1000;
        client.MovePointer(X + 150, TitleY);
        client.Button(BTN_LEFT, true);
        for (int i = 1; i <= 10; ++i)
            client.MovePointer(X + 150 + (x - X - 150) * i / 10, TitleY + (y - TitleY) * i / 10);
        client.Button(BTN_LEFT, false);
    };
    // Not before Windows 7, unless the user wants it
    client.Drag(X + 150, TitleY, 0, 300, BTN_LEFT);
    client.Sync();
    CHECK(window.width == 300);
    client.Drag(0, 300, X + 150, TitleY, BTN_LEFT);
    client.Sync();

    Apply(client, { { "Appearance", "SnapWindows", "true" } });
    drag(0, 300);
    CHECK(client.WaitFor([&] { return window.width > 600 && window.width <= 640; }));
    auto image = client.Screenshot();
    CHECK(client.WaitFor([&] { image = client.Screenshot(); return image->At(100, 400) == Green && image->At(700, 400) != Green; }));
    // Pulled away again, it has its size of before.
    client.time += 1000;
    client.MovePointer(300, 10);
    client.Button(BTN_LEFT, true);
    for (int i = 1; i <= 10; ++i)
        client.MovePointer(300 + 20 * i, 10 + 15 * i);
    client.Button(BTN_LEFT, false);
    CHECK(client.WaitFor([&] { return window.width == 300 && window.height == 200; }));
    CHECK(ConfigFile {}.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
}

TEST(ThemeReloads)
{
    Client client;
    TestWindow window(client, "Theme", Green);
    auto const choose = [](char const* name) {
        ConfigFile settings;
        settings.Set("Theme", "Scheme", name);
        CHECK(settings.Save(XdgPaths::SettingsFile()));
    };
    // At once when asked.
    choose("Windows Classic");
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges == 1; }));
    auto image = client.Screenshot();
    CHECK(image->At(X - 1, Y + 50) == 0xc0c0c0);
    CHECK(image->At(X, Y - 19) == 0x000080);

    // Otherwise when the file is seen to have changed.
    choose("Windows Standard");
    CHECK(client.WaitFor([&] { return client.themeChanges == 2; }));
    image = client.Screenshot();
    CHECK(image->At(5, 5) == Desktop);
}

// These come last: once the pointer was captured, wlroots goes on drawing it
// into the picture, where the other tests would see it.
TEST(TextCursorContrasts)
{
    Client client;
    client.StartInput();
    // The pointer's place is a fraction of the screen, which is exact here.
    auto const& shape = Named("text");
    // Whether all of its opaque pixels are dark, or light. They are the inverted
    // colors of the window, or black and white while a picture is taken.
    auto const has = [&](int x, int y, bool light) {
        auto const image = client.Screenshot(true);
        for (int i = 0; i < int(shape.pixels.size()); ++i) {
            if (shape.pixels[std::size_t(i)] == 0xff000000 && image->At(x - shape.hotX + i % shape.width, y - shape.hotY + i / shape.width) % 256 / 32 != (light ? 7 : 0))
                return false;
        }
        return true;
    };
    auto const show = [&] {
        auto* device = wp_cursor_shape_manager_v1_get_pointer(client.cursorShapes, client.seatPointer);
        wp_cursor_shape_device_v1_set_shape(device, client.enterSerial, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
        wp_cursor_shape_device_v1_destroy(device);
        client.Sync();
    };
    {
        TestWindow light(client, "Light", 0xf0f0f0);
        client.MovePointer(640, 360);
        CHECK(client.WaitFor([&] { return client.pointerSurface == light.surface; }));
        show();
        CHECK(client.WaitFor([&] { return has(640, 360, false); }));
    }
    TestWindow dark(client, "Dark", 0x101010);
    client.MovePointer(641, 360);
    client.MovePointer(640, 360);
    CHECK(client.WaitFor([&] { return client.pointerSurface == dark.surface; }));
    show();
    CHECK(client.WaitFor([&] { return has(640, 360, true); }));
    client.MovePointer(720, 360);
    CHECK(client.WaitFor([&] { return has(720, 360, true); }));
}

// As notes do, which are where they were the last time
TEST(OpensWhereItWas)
{
    Client client;
    client.StartInput();
    Client::opensAt = { 700, 400 };
    TestWindow const window(client, "Note", 0xff123456, 200, 150, false);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(705, 405) == 0x123456 && client.Screenshot()->At(695, 395) != 0x123456; }));
    CHECK(client.WaitFor([&] { return client.lastPlace == std::pair { 700, 400 }; }));
    // A place that no screen has any more
    Client::opensAt = { 9000, 9000 };
    TestWindow const other(client, "Lost", 0xff654321, 200, 150, false);
    CHECK(client.WaitFor([&] { return client.lastPlace.first > 0 && client.lastPlace.first < 1280 && client.lastPlace != std::pair { 700, 400 }; }));
}

TEST(CursorsFollowTheAction)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Cursors", Green);
    client.MovePointer(100, 100);
    CHECK(HasCursor(client, 100, 100, "default"));
    client.MovePointer(X + 100, TitleY);
    CHECK(HasCursor(client, X + 100, TitleY, "default"));

    // Moving a window by its titlebar does not change it.
    client.Button(BTN_LEFT, true);
    CHECK(HasCursor(client, X + 100, TitleY, "default"));
    client.MovePointer(X + 60, TitleY + 50);
    CHECK(HasCursor(client, X + 60, TitleY + 50, "default"));
    client.Button(BTN_LEFT, false);
    CHECK(HasCursor(client, X + 60, TitleY + 50, "default"));
    client.time += 1000;
    client.Drag(X + 60, TitleY + 50, X + 100, TitleY, BTN_LEFT);

    client.MovePointer(X + 150, Y + 202);
    CHECK(HasCursor(client, X + 150, Y + 202, "ns-resize"));
    client.MovePointer(X + 302, Y + 202);
    CHECK(HasCursor(client, X + 302, Y + 202, "nwse-resize"));
    client.Button(BTN_LEFT, true);
    client.MovePointer(X + 322, Y + 222);
    CHECK(HasCursor(client, X + 322, Y + 222, "nwse-resize"));
    client.Button(BTN_LEFT, false);
}

TEST(CursorsForDragAndDrop)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Drag", Green);
    auto* device = wl_data_device_manager_get_data_device(client.dataManager, client.seat);
    static wl_data_offer_listener const offerListener = {
        .offer = [](void*, wl_data_offer*, char const*) {},
        .source_actions = [](void*, wl_data_offer*, std::uint32_t) {},
        .action = [](void*, wl_data_offer*, std::uint32_t) {},
    };
    // Takes what is dropped on the left half of the window.
    struct State {
        wl_data_offer* offer { nullptr };
        std::uint32_t serial { 0 };
        bool left { false };
        void Answer()
        {
            wl_data_offer_accept(offer, serial, left ? "text/plain" : nullptr);
            wl_data_offer_set_actions(offer, left ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : 0, left ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : 0);
        }
    } state;
    static wl_data_device_listener const deviceListener = {
        .data_offer = [](void*, wl_data_device*, wl_data_offer* offer) { wl_data_offer_add_listener(offer, &offerListener, nullptr); },
        .enter = [](void* data, wl_data_device*, std::uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t, wl_data_offer* offer) {
            *static_cast<State*>(data) = { offer, serial, wl_fixed_to_int(x) < 150 };
            static_cast<State*>(data)->Answer(); },
        .leave = [](void*, wl_data_device*) {},
        .motion = [](void* data, wl_data_device*, std::uint32_t, wl_fixed_t x, wl_fixed_t) {
            static_cast<State*>(data)->left = wl_fixed_to_int(x) < 150;
            static_cast<State*>(data)->Answer(); },
        .drop = [](void*, wl_data_device*) {},
        .selection = [](void*, wl_data_device*, wl_data_offer*) {},
    };
    wl_data_device_add_listener(device, &deviceListener, &state);
    auto* source = wl_data_device_manager_create_data_source(client.dataManager);
    static wl_data_source_listener const sourceListener = {
        .target = [](void*, wl_data_source*, char const*) {},
        .send = [](void*, wl_data_source*, char const*, int fd) { ::close(fd); },
        .cancelled = [](void*, wl_data_source*) {},
        .dnd_drop_performed = [](void*, wl_data_source*) {},
        .dnd_finished = [](void*, wl_data_source*) {},
        .action = [](void*, wl_data_source*, std::uint32_t) {},
    };
    wl_data_source_add_listener(source, &sourceListener, nullptr);
    wl_data_source_offer(source, "text/plain");
    wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);

    client.MovePointer(X + 200, Y + 50);
    client.Button(BTN_LEFT, true);
    CHECK(client.WaitFor([&] { return client.clicks == 1; }));
    wl_data_device_start_drag(device, source, window.surface, nullptr, client.clickSerial);
    client.Sync();
    // The sign appears without waiting for the pointer to move.
    CHECK(HasCursor(client, X + 200, Y + 50, "not-allowed"));
    client.MovePointer(X + 60, Y + 50);
    CHECK(client.WaitFor([&] { return HasCursor(client, X + 60, Y + 50, "copy"); }));
    client.MovePointer(X + 210, Y + 50);
    CHECK(client.WaitFor([&] { return HasCursor(client, X + 210, Y + 50, "not-allowed"); }));
    client.MovePointer(100, 100);
    CHECK(HasCursor(client, 100, 100, "not-allowed"));
    client.Button(BTN_LEFT, false);
    CHECK(client.WaitFor([&] { return HasCursor(client, 100, 100, "default"); }));
}
