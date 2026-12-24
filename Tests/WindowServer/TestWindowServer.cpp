// SPDX-License-Identifier: BSD-2-Clause
// Runs as the session command of a headless WindowServer, which has one
// output of 1280x720 pixels.
#include "TestHarness.h"

#include "TestClient.h"

#include <LibSereneCore/ConfigFile.h>
#include <LibSereneCore/XdgPaths.h>

#include <linux/input-event-codes.h>

using namespace Serene;
using namespace Serene::Test;

namespace {

// Where a lone 300x200 window goes: 308x228 with its frame, centered.
constexpr int X = 490;
constexpr int Y = 270;
constexpr int TitleY = Y - 10;
constexpr int CloseX = X + 300 - 2 - 7;
constexpr int MaximizeX = CloseX - 15;
constexpr int MinimizeX = MaximizeX - 15;

constexpr std::uint32_t Desktop = 0x505050;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Blue = 0x0000aa;

}

TEST(WindowHasSerenityFrame)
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
    // Its shadow darkens the desktop on every side, and ends 15 pixels away.
    for (auto const [x, y] : { std::pair { X - 5, Y + 100 }, { X + 304, Y + 100 }, { X + 100, Y - 25 }, { X + 100, Y + 204 } })
        CHECK((image->At(x, y) & 0xff) < 0x50);
    CHECK(image->At(X - 20, Y + 100) == Desktop);
    // The titlebar: gradient at its left end, stripes, and the X of the close button.
    CHECK(image->At(X, Y - 20) == 0x6e2209);
    CHECK(image->At(MinimizeX - 12, Y - 18) == 0x6e2209);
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
        serene_shell_v1_reload_theme(client.shell);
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

TEST(MaximizeRespectsPanels)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Maximize", Green);
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, Blue);
    CHECK(panel.width == 1280 && panel.height == 28);

    client.Click(MaximizeX, TitleY, BTN_LEFT);
    CHECK(client.WaitFor([&] { return window.width == 1280 && window.height == 720 - 28 - 20; }));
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
    CHECK(client.WaitFor([&] { return first.width == 640 - 8 && first.height == 720 - 28; }));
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
    CHECK(client.workspaceCount == 4 && client.workspace == 0);
    TestWindow window(client, "Workspace", Green);

    serene_shell_v1_switch_workspace(client.shell, 1);
    CHECK(client.WaitFor([&] { return client.workspace == 1; }));
    CHECK(client.Screenshot()->At(X, Y) == Desktop);
    CHECK(client.WaitFor([&] { return !window.Has(XDG_TOPLEVEL_STATE_ACTIVATED); }));

    auto* foreign = client.Window("Workspace");
    CHECK(foreign);
    if (foreign)
        serene_shell_v1_set_toplevel_workspace(client.shell, foreign->handle, 1);
    client.Sync();
    CHECK(client.Screenshot()->At(X, Y) == Green);

    // There is no workspace 99, and the shortcut goes back around to the first.
    serene_shell_v1_switch_workspace(client.shell, 99);
    client.Sync();
    CHECK(client.workspace == 1);
    client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTALT, KEY_LEFT });
    CHECK(client.WaitFor([&] { return client.workspace == 0; }));
}

TEST(WindowMenu)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Menu", Green);
    client.Click(X + 150, TitleY, BTN_RIGHT);
    int const left = X + 150;
    int const top = TitleY;
    auto const image = client.Screenshot();
    CHECK(image->At(left, top) == 0x000000);
    CHECK(image->At(left + 5, top + 5) == 0xdbd8d1); // the stripe
    CHECK(image->At(left + 27, top + 5) == 0xffffff);

    // A click elsewhere only closes the menu.
    client.Click(20, 20, BTN_LEFT);
    client.Sync();
    CHECK(client.Screenshot()->At(left + 5, top + 5) != 0xdbd8d1);
    CHECK(!window.closed);

    // By keyboard, the last item is Close.
    client.Click(X + 150, TitleY, BTN_RIGHT);
    client.Shortcut({ KEY_UP });
    client.Shortcut({ KEY_ENTER });
    CHECK(client.WaitFor([&] { return window.closed; }));
}

TEST(ThemeReloads)
{
    Client client;
    TestWindow window(client, "Theme", Green);
    auto const choose = [](char const* name) {
        ConfigFile settings;
        settings.Set("Theme", "Name", name);
        CHECK(settings.Save(XdgPaths::SettingsFile()));
    };
    // At once when asked.
    choose("Redmond98");
    serene_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges == 1; }));
    auto image = client.Screenshot();
    CHECK(image->At(5, 5) == 0x008080);
    CHECK(image->At(X, Y - 19) == 0x0a246a); // this titlebar is a pixel lower

    // Otherwise when the file is seen to have changed.
    choose("Default");
    CHECK(client.WaitFor([&] { return client.themeChanges == 2; }));
    image = client.Screenshot();
    CHECK(image->At(5, 5) == Desktop);
}
