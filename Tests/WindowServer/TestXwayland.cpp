// SPDX-License-Identifier: BSD-2-Clause
// Opens X11 windows in a headless WindowServer. Skipped without Xwayland.
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "TestClient.h"

#include <fstream>

#include <algorithm>
#include <fcntl.h>
#include <functional>
#include <linux/input-event-codes.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xinput.h>

using namespace Vitre::Test;

namespace {

// As in TestWindowServer: where a lone 300x200 window goes.
constexpr int X = 490;
constexpr int Y = 269;
constexpr int TitleY = Y - 10;
constexpr int CloseX = X + 300 - 2 - 7;
constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Red = 0xaa0000;

struct X11 {
    xcb_connection_t* connection;
    xcb_screen_t* screen;
    int keyPresses { 0 };
    int buttonPresses { 0 };
    bool closeRequested { false };
    int width { 0 };
    int height { 0 };
    int x { 0 };
    int y { 0 };

    X11()
        : connection(xcb_connect(nullptr, nullptr))
        , screen(xcb_setup_roots_iterator(xcb_get_setup(connection)).data)
    {
        if (xcb_connection_has_error(connection)) {
            std::cerr << "cannot connect to Xwayland\n";
            std::exit(1);
        }
    }
    ~X11() { xcb_disconnect(connection); }
    X11(X11 const&) = delete;
    X11& operator=(X11 const&) = delete;

    xcb_atom_t Atom(std::string const& name) const
    {
        auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, std::uint16_t(name.size()), name.c_str()), nullptr);
        auto const atom = reply->atom;
        std::free(reply);
        return atom;
    }

    xcb_window_t Create(std::string const& title, std::uint32_t color, int left, int top, int w, int h, bool popup, std::function<void(xcb_window_t)> const& prepare = {})
    {
        auto const window = xcb_generate_id(connection);
        std::uint32_t const values[] = { color, popup,
            XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_STRUCTURE_NOTIFY };
        xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screen->root, std::int16_t(left), std::int16_t(top),
            std::uint16_t(w), std::uint16_t(h), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
            XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, std::uint32_t(title.size()), title.c_str());
        auto const deleteWindow = Atom("WM_DELETE_WINDOW");
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, window, Atom("WM_PROTOCOLS"), XCB_ATOM_ATOM, 32, 1, &deleteWindow);
        if (prepare)
            prepare(window);
        xcb_map_window(connection, window);
        xcb_flush(connection);
        return window;
    }

    void Handle()
    {
        while (auto* event = xcb_poll_for_event(connection)) {
            switch (event->response_type & 0x7f) {
            case XCB_KEY_PRESS:
                ++keyPresses;
                break;
            case XCB_BUTTON_PRESS:
                ++buttonPresses;
                break;
            case XCB_CLIENT_MESSAGE:
                closeRequested = true;
                break;
            case XCB_CONFIGURE_NOTIFY: {
                auto const* configure = reinterpret_cast<xcb_configure_notify_event_t*>(event);
                width = configure->width;
                height = configure->height;
                x = configure->x;
                y = configure->y;
                break;
            }
            default:
                break;
            }
            std::free(event);
        }
    }
};

// The windows of the previous test close a little after it ends.
void WaitForEmptyDesktop(Client& client)
{
    CHECK(client.WaitFor([&] {
        return std::all_of(client.foreign.begin(), client.foreign.end(), [](auto const& window) { return window->closed; });
    }));
}

bool WaitForPixel(Client& client, X11& x11, int x, int y, std::uint32_t color)
{
    if (client.WaitFor([&] {
            x11.Handle();
            return client.Screenshot()->At(x, y) == color;
        }))
        return true;
    // Say what there is instead.
    auto const image = client.Screenshot();
    int left = image->width, top = image->height, right = -1, bottom = -1;
    for (int py = 0; py < image->height; ++py) {
        for (int px = 0; px < image->width; ++px) {
            if (image->At(px, py) != color)
                continue;
            left = std::min(left, px);
            top = std::min(top, py);
            right = std::max(right, px);
            bottom = std::max(bottom, py);
        }
    }
    std::cerr << "wanted " << std::hex << color << " but found " << image->At(x, y) << std::dec << " at " << x << ',' << y
              << "; that color is within " << left << ',' << top << " to " << right << ',' << bottom << ". The X11 window is "
              << x11.width << 'x' << x11.height << " at " << x11.x << ',' << x11.y << ". Windows:";
    for (auto const& window : client.foreign)
        std::cerr << ' ' << window->title << (window->closed ? " (closed)" : "");
    std::cerr << '\n';
    return false;
}

}

TEST(WindowIsFramedAndUsable)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    x11.Create("X11 Window", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X, Y, Green));
    auto const image = client.Screenshot();
    CHECK(image->At(X + 299, Y + 199) == Green);
    CHECK(image->At(X - 1, Y + 50) == 0xd4d0c8);
    CHECK(image->At(CloseX, TitleY) == 0x000000);
    CHECK(client.WaitFor([&] { return client.Window("X11 Window") != nullptr; }));
    // The program must know where it is, or its menus would be misplaced.
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.x == X && x11.y == Y; }));

    client.Shortcut({ KEY_A });
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.keyPresses > 0; }));
    client.Click(X + 20, Y + 20, BTN_LEFT);
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.buttonPresses == 1; }));

    client.Drag(X + 100, TitleY, X + 60, TitleY + 30, BTN_LEFT);
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.x == X - 40 && x11.y == Y + 30; }));
    CHECK(WaitForPixel(client, x11, X - 40, Y + 30, Green));
    client.Click(CloseX - 40, TitleY + 30, BTN_LEFT);
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.closeRequested; }));
}

// Wine looks for the space without the taskbar itself.
TEST(TellsWherePanelsAre)
{
    Client client;
    X11 x11;
    auto const area = [&](char const* name) {
        std::vector<std::uint32_t> values;
        auto* reply = xcb_get_property_reply(x11.connection, xcb_get_property(x11.connection, 0, x11.screen->root, x11.Atom(name), XCB_ATOM_CARDINAL, 0, 16), nullptr);
        if (reply) {
            auto const* first = static_cast<std::uint32_t const*>(xcb_get_property_value(reply));
            values.assign(first, first + reply->value_len);
        }
        std::free(reply);
        return values;
    };
    std::vector<std::uint32_t> const all { 0, 0, 1280, 720 };
    std::vector<std::uint32_t> const rest { 0, 0, 1280, 692 };
    CHECK(client.WaitFor([&] { return area("_NET_WORKAREA") == all && area("_GTK_WORKAREAS_D0") == all; }));
    TestPanel panel(client, 28, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE, 0x0000aa);
    CHECK(client.WaitFor([&] { return area("_NET_WORKAREA") == rest && area("_GTK_WORKAREAS_D0") == rest; }));
}

TEST(WindowMaximizesAndResizes)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    x11.Create("Maximize", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X, Y, Green));
    client.Drag(X - 3, Y + 100, X - 53, Y + 100, BTN_LEFT);
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.width == 350; }));
    CHECK(WaitForPixel(client, x11, X - 50, Y + 100, Green));
    CHECK(client.Screenshot()->At(X + 300, Y + 100) == 0xd4d0c8); // the right edge stayed

    client.Shortcut({ KEY_LEFTMETA, KEY_UP });
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.width == 1280 && x11.height == 701; }));
    client.Shortcut({ KEY_LEFTMETA, KEY_UP });
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.width == 350 && x11.height == 200; }));
}

// Wine's way of locking the pointer: put it back after every move. Games hide it, and
// for other programs Wine only does so for the moment in which it puts it back, as X11 does
// nothing otherwise (Xwayland needs that).
static void TurnTheCamera(bool isHidden, bool hasPen = false)
{
    // A pen tells where it is and not how far it went, and is no nearer to an edge for it.
    std::ofstream pen;
    auto const tell = [&](std::string const& line) {
        pen << line << std::endl;
        ::usleep(3000);
    };
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const window = x11.Create("Camera", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    client.MovePointer(X + 150, Y + 100);
    auto const pixmap = xcb_generate_id(x11.connection);
    xcb_create_pixmap(x11.connection, 1, pixmap, x11.screen->root, 16, 16);
    auto const gc = xcb_generate_id(x11.connection);
    std::uint32_t const color = isHidden ? 0 : 1;
    xcb_create_gc(x11.connection, gc, pixmap, XCB_GC_FOREGROUND, &color);
    xcb_rectangle_t const all { 0, 0, 16, 16 };
    xcb_poly_fill_rectangle(x11.connection, pixmap, gc, 1, &all);
    auto const cursor = xcb_generate_id(x11.connection);
    xcb_create_cursor(x11.connection, cursor, pixmap, pixmap, 0xffff, 0, 0, 0, 0, 0, 0, 0);
    std::uint32_t const none = 0;
    xcb_change_gc(x11.connection, gc, XCB_GC_FOREGROUND, &none);
    auto const nothing = xcb_generate_id(x11.connection);
    xcb_create_pixmap(x11.connection, 1, nothing, x11.screen->root, 16, 16);
    xcb_poly_fill_rectangle(x11.connection, nothing, gc, 1, &all);
    auto const hidden = xcb_generate_id(x11.connection);
    xcb_create_cursor(x11.connection, hidden, nothing, nothing, 0, 0, 0, 0, 0, 0, 0, 0);
    std::uint32_t const values[] = { XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_STRUCTURE_NOTIFY, cursor };
    xcb_change_window_attributes(x11.connection, window, XCB_CW_EVENT_MASK | XCB_CW_CURSOR, values);
    auto const settle = [&] { std::free(xcb_get_input_focus_reply(x11.connection, xcb_get_input_focus(x11.connection), nullptr)); };
    settle();
    if (hasPen) {
        pen.open(std::string(std::getenv("XDG_RUNTIME_DIR")) + "/late-tablet");
        tell("plug");
        tell("in");
        tell("move " + std::to_string(X + 150) + ' ' + std::to_string(Y + 100));
        tell("button " + std::to_string(BTN_STYLUS) + " 1");
    }
    else
        client.Button(BTN_RIGHT, true); // the window gets no other events until it is released
    // On the whole screen, as Wine does
    auto const center = [&] {
        xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, &hidden);
        xcb_warp_pointer(x11.connection, x11.screen->root, x11.screen->root, 0, 0, 0, 0, X + 150, Y + 100);
        xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, &cursor);
    };
    center();
    settle();
    ::usleep(200000);

    int moved = 0;
    for (int i = 0; i < 40; ++i) {
        hasPen ? tell("move " + std::to_string(X + 150 + (i + 1) * 12) + ' ' + std::to_string(Y + 100)) : client.MovePointerBy(50, 0);
        // Until the move arrived, and the pointer is back.
        bool const came = client.WaitFor([&] {
            bool arrived = false;
            while (auto* event = xcb_poll_for_event(x11.connection)) {
                if ((event->response_type & 0x7f) == XCB_MOTION_NOTIFY) {
                    int const dx = reinterpret_cast<xcb_motion_notify_event_t*>(event)->event_x - 150;
                    moved += dx;
                    arrived = arrived || dx;
                }
                std::free(event);
            }
            return arrived;
        });
        if (!came && !(hasPen && i < 2)) // it stays in its place at first, as a hand trembles
            break;
        center();
        settle();
    }
    int const expected = hasPen ? 480 : 2000;
    if (std::abs(moved - expected) > (hasPen ? 3 : 0))
        std::cerr << "moved " << moved << '\n';
    CHECK(std::abs(moved - expected) <= (hasPen ? 3 : 0));
    if (!isHidden) {
        // The pointer that is seen stays where it is held.
        CHECK(client.WaitFor([&] {
            auto const image = client.Screenshot(true);
            return image->At(X + 155, Y + 105) == 0xff0000 && image->At(X + 205, Y + 105) == Green;
        }));
    }
    hasPen ? tell("button " + std::to_string(BTN_STYLUS) + " 0") : client.Button(BTN_RIGHT, false);
}

static double PlaceIn(X11 const& x11, xcb_window_t window)
{
    auto* reply = xcb_query_pointer_reply(x11.connection, xcb_query_pointer(x11.connection, window), nullptr);
    double const x = reply ? reply->win_x : -1;
    std::free(reply);
    return x;
}

// Wine's ClipCursor: the pointer has to stay in a small window that nobody sees, for Roblox
// Studio at a single point. Xwayland only speaks of the whole window, so what was seen went on
// while the program thought that the pointer was still where it had been.
TEST(StaysWhereAProgramKeepsIt)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const window = x11.Create("Clip", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    auto const other = xcb_connect(nullptr, nullptr); // another program, as the wineserver is
    auto const inside = xcb_generate_id(other);
    std::uint32_t const values[] = { 1, XCB_EVENT_MASK_POINTER_MOTION };
    auto const clip = [&](int x, int y, int width, int height) {
        std::uint32_t const place[] = { std::uint32_t(x), std::uint32_t(y), std::uint32_t(width), std::uint32_t(height) };
        xcb_configure_window(other, inside, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, place);
        xcb_map_window(other, inside);
        std::free(xcb_grab_pointer_reply(other, xcb_grab_pointer(other, false, inside, XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_BUTTON_RELEASE, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, inside, XCB_NONE, XCB_CURRENT_TIME), nullptr));
        ::usleep(50000);
    };
    xcb_create_window(other, XCB_COPY_FROM_PARENT, inside, x11.screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
    client.MovePointer(X + 150, Y + 100);
    clip(X + 150, Y + 100, 1, 1);
    for (int i = 0; i < 100; ++i)
        client.MovePointerBy(1.6, 0.4);
    client.Sync();
    ::usleep(50000);
    CHECK(PlaceIn(x11, window) == 150);
    // Free again, it goes on from there and not from where it would have been.
    xcb_ungrab_pointer(other, XCB_CURRENT_TIME);
    xcb_flush(other);
    ::usleep(50000);
    client.MovePointerBy(10, 0);
    CHECK(client.WaitFor([&] { return PlaceIn(x11, window) == 160; }));
    // A larger one: only its edges stop it.
    clip(X + 100, Y + 50, 100, 80);
    client.MovePointerBy(500, 0);
    client.Sync();
    ::usleep(50000);
    CHECK(PlaceIn(x11, window) == 199);
    // One who is gone keeps nothing.
    xcb_disconnect(other);
    ::usleep(100000);
    client.MovePointerBy(50, 0);
    CHECK(client.WaitFor([&] { return PlaceIn(x11, window) == 249; }));
}

// An editor that puts the pointer back once for each picture that it draws, and Wine as
// Vinegar has it, which hides the pointer for just that moment.
TEST(EditorsThatDrawSlowlyTurnTheCamera)
{
    Client client;
    client.StartInput();
    X11 x11;
    WaitForEmptyDesktop(client);
    static constexpr int X = 640 - 150, Y = 360 - 100;
    auto const window = x11.Create("Editor", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    client.MovePointer(X + 150, Y + 100);
    auto const cursorOf = [&](std::uint32_t color) {
        auto const pixmap = xcb_generate_id(x11.connection);
        xcb_create_pixmap(x11.connection, 1, pixmap, x11.screen->root, 16, 16);
        auto const gc = xcb_generate_id(x11.connection);
        xcb_create_gc(x11.connection, gc, pixmap, XCB_GC_FOREGROUND, &color);
        xcb_rectangle_t const all { 0, 0, 16, 16 };
        xcb_poly_fill_rectangle(x11.connection, pixmap, gc, 1, &all);
        auto const cursor = xcb_generate_id(x11.connection);
        xcb_create_cursor(x11.connection, cursor, pixmap, pixmap, 0xffff, 0, 0, 0, 0, 0, 0, 0);
        return cursor;
    };
    auto const shown = cursorOf(1), hidden = cursorOf(0);
    std::uint32_t const values[] = { XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_STRUCTURE_NOTIFY, shown };
    xcb_change_window_attributes(x11.connection, window, XCB_CW_EVENT_MASK | XCB_CW_CURSOR, values);
    std::free(xcb_get_input_focus_reply(x11.connection, xcb_get_input_focus(x11.connection), nullptr));
    client.Button(BTN_RIGHT, true);
    ::usleep(100000);
    int moved = 0;
    auto const draw = [&] {
        auto* reply = xcb_query_pointer_reply(x11.connection, xcb_query_pointer(x11.connection, window), nullptr);
        moved += reply ? reply->win_x - 150 : 0;
        std::free(reply);
        xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, &hidden);
        xcb_warp_pointer(x11.connection, XCB_NONE, x11.screen->root, 0, 0, 0, 0, X + 150, Y + 100);
        xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, &shown);
        xcb_flush(x11.connection);
        while (auto* event = xcb_poll_for_event(x11.connection))
            std::free(event);
    };
    for (int i = 0; i < 600; ++i) {
        client.MovePointerBy(1, 0);
        ::usleep(1000);
        if (i % 20 == 19)
            draw();
    }
    ::usleep(100000);
    draw();
    if (std::abs(moved - 600) > 40)
        std::cerr << "moved " << moved << '\n';
    CHECK(std::abs(moved - 600) <= 40);
    client.Button(BTN_RIGHT, false);
}

// Once, something was lost after many quick drags, and then none went anywhere.
TEST(ManyDragsAllMove)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const window = x11.Create("Drags", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    for (int i = 0; i < 300; ++i) {
        client.MovePointer(X + 100, Y + 100);
        client.Button(BTN_RIGHT, true);
        for (int j = 0; j < 4; ++j)
            client.MovePointerBy(1, 0);
        client.Button(BTN_RIGHT, false);
    }
    client.MovePointer(X + 100, Y + 100);
    client.Button(BTN_RIGHT, true);
    for (int i = 0; i < 50; ++i)
        client.MovePointerBy(1, 0);
    bool const isThere = client.WaitFor([&] { return PlaceIn(x11, window) == 150; });
    if (!isThere)
        std::cerr << "at " << PlaceIn(x11, window) << " instead of 150\n";
    CHECK(isThere);
    client.Button(BTN_RIGHT, false);
}

// A slow mouse moves by less than a pixel at a time, which must not get lost
// when a program puts the pointer back.
static void TurnSlowly(bool isHidden)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const window = x11.Create("Slowly", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    auto const pixmap = xcb_generate_id(x11.connection);
    auto const none = xcb_generate_id(x11.connection);
    xcb_create_pixmap(x11.connection, 1, pixmap, window, 1, 1);
    auto const gc = xcb_generate_id(x11.connection);
    std::uint32_t const zero = 0;
    xcb_create_gc(x11.connection, gc, pixmap, XCB_GC_FOREGROUND, &zero);
    xcb_rectangle_t const all { 0, 0, 1, 1 };
    xcb_poly_fill_rectangle(x11.connection, pixmap, gc, 1, &all);
    xcb_create_cursor(x11.connection, none, pixmap, pixmap, 0, 0, 0, 0, 0, 0, 0, 0);
    std::uint32_t const hidden = none;
    std::uint32_t const shown = XCB_NONE;
    client.MovePointer(X + 150, Y + 100);
    client.Button(BTN_RIGHT, true);
    xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, isHidden ? &hidden : &shown);
    double moved = 0;
    for (int i = 0; i < 150; ++i) {
        client.MovePointerBy(0.8, 0);
        ::usleep(1000);
        // Once for each picture, as programs do
        if (double const x = PlaceIn(x11, window); i % 16 == 15 && x != 150) {
            moved += x - 150;
            // Wine hides it for the moment in which it does this.
            xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, &hidden);
            xcb_warp_pointer(x11.connection, XCB_NONE, x11.screen->root, 0, 0, 0, 0, X + 150, Y + 100);
            xcb_change_window_attributes(x11.connection, window, XCB_CW_CURSOR, isHidden ? &hidden : &shown);
            xcb_flush(x11.connection);
        }
    }
    ::usleep(50000);
    moved += PlaceIn(x11, window) - 150;
    // A move can still be on its way just as the pointer is put back.
    if (std::abs(moved - 120) > 15)
        std::cerr << "moved " << moved << '\n';
    CHECK(std::abs(moved - 120) <= 15);
    client.Button(BTN_RIGHT, false);
}

TEST(SlowMovesCountWithThePointer) { TurnSlowly(false); }
TEST(SlowMovesCountWithoutThePointer) { TurnSlowly(true); }

// All programs of X11 are one client of the compositor, which it has started itself. A
// program for drawing among them still gets the pen with its pressure, and all others a mouse.
static double PressureIn(char const* program)
{
    Client client;
    client.StartInput();
    X11 x11;
    WaitForEmptyDesktop(client);
    static constexpr int X = 640 - 150, Y = 360 - 100;
    auto const window = x11.Create(program, Green, 0, 0, 300, 200, false, [&](xcb_window_t created) {
        auto names = std::string(program) + '\0' + program + '\0';
        xcb_change_property(x11.connection, XCB_PROP_MODE_REPLACE, created, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, std::uint32_t(names.size()), names.data());
    });
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    std::free(xcb_input_xi_query_version_reply(x11.connection, xcb_input_xi_query_version(x11.connection, 2, 2), nullptr));
    struct {
        xcb_input_event_mask_t head;
        std::uint32_t mask;
    } const wanted { { XCB_INPUT_DEVICE_ALL, 1 }, XCB_INPUT_XI_EVENT_MASK_MOTION | XCB_INPUT_XI_EVENT_MASK_BUTTON_PRESS };
    xcb_input_xi_select_events(x11.connection, window, 1, &wanted.head);
    std::free(xcb_get_input_focus_reply(x11.connection, xcb_get_input_focus(x11.connection), nullptr));
    std::ofstream pen(std::string(std::getenv("XDG_RUNTIME_DIR")) + "/late-tablet");
    auto const tell = [&](std::string const& line) { pen << line << std::endl; };
    // Programs only look for pens when they start, but drivers may bring one later.
    auto* devices = xcb_input_xi_query_device_reply(x11.connection, xcb_input_xi_query_device(x11.connection, XCB_INPUT_DEVICE_ALL), nullptr);
    bool hasPen = false;
    for (auto it = xcb_input_xi_query_device_infos_iterator(devices); it.rem; xcb_input_xi_device_info_next(&it))
        hasPen = hasPen || std::string_view(xcb_input_xi_device_info_name(it.data), std::size_t(xcb_input_xi_device_info_name_length(it.data))).find("stylus") != std::string_view::npos;
    std::free(devices);
    CHECK(hasPen);
    tell("nameless");
    tell("plug");
    tell("in");
    tell("move " + std::to_string(X + 100) + ' ' + std::to_string(Y + 100));
    tell("tip 1");
    bool isPressed = false;
    double most = 0;
    for (int i = 1; i <= 20; ++i) {
        tell("move " + std::to_string(X + 100 + 4 * i) + ' ' + std::to_string(Y + 100) + ' ' + std::to_string(i / 25.0));
        ::usleep(10000);
    }
    client.WaitFor([&] {
        while (auto* event = xcb_poll_for_event(x11.connection)) {
            auto const* generic = reinterpret_cast<xcb_ge_generic_event_t*>(event);
            if ((event->response_type & 0x7f) == XCB_GE_GENERIC && (generic->event_type == XCB_INPUT_MOTION || generic->event_type == XCB_INPUT_BUTTON_PRESS)) {
                auto const* moved = reinterpret_cast<xcb_input_button_press_event_t const*>(event);
                isPressed = isPressed || generic->event_type == XCB_INPUT_BUTTON_PRESS;
                auto const* mask = xcb_input_button_press_valuator_mask(moved);
                auto const* value = xcb_input_button_press_axisvalues(moved);
                for (int axis = 0; axis < 32 * xcb_input_button_press_valuator_mask_length(moved); ++axis) {
                    if (!(mask[axis / 32] >> (axis % 32) & 1))
                        continue;
                    if (axis == 2) // the third one is the pressure
                        most = std::max(most, value->integral / 65535.0);
                    ++value;
                }
            }
            std::free(event);
        }
        return isPressed && most > 0.75;
    });
    tell("tip 0");
    tell("out");
    CHECK(isPressed);
    return most;
}

TEST(DrawsWithThePressureOfAPen) { CHECK(std::abs(PressureIn("krita") - 0.8) < 0.03); }
TEST(OthersGetAMouseForAPen) { CHECK(PressureIn("Plain") == 0); }

TEST(TurnsTheCameraWithAPen) { TurnTheCamera(false, true); }
TEST(GamesTurnTheCamera) { TurnTheCamera(true); }
TEST(EditorsTurnTheCamera) { TurnTheCamera(false); }

// What is copied on one side can be pasted on the other. The Wine of Vinegar only sends
// that it has something once it hears of anything else, and that is after its window was
// left (`isLate`).
static void ShareTheClipboard(bool isLate)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    auto* device = wl_data_device_manager_get_data_device(client.dataManager, client.seat);
    struct State {
        wl_data_offer* offer { nullptr };
        std::vector<std::string> types;
        std::vector<std::string> coming;
    } state;
    static wl_data_offer_listener const offerListener = {
        .offer = [](void* data, wl_data_offer*, char const* type) { static_cast<State*>(data)->coming.push_back(type); },
        .source_actions = [](void*, wl_data_offer*, std::uint32_t) {},
        .action = [](void*, wl_data_offer*, std::uint32_t) {},
    };
    static wl_data_device_listener const deviceListener = {
        .data_offer = [](void* data, wl_data_device*, wl_data_offer* offer) {
            static_cast<State*>(data)->coming.clear();
            wl_data_offer_add_listener(offer, &offerListener, data); },
        .enter = [](void*, wl_data_device*, std::uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer*) {},
        .leave = [](void*, wl_data_device*) {},
        .motion = [](void*, wl_data_device*, std::uint32_t, wl_fixed_t, wl_fixed_t) {},
        .drop = [](void*, wl_data_device*) {},
        .selection = [](void* data, wl_data_device*, wl_data_offer* offer) {
            auto& now = *static_cast<State*>(data);
            now.offer = offer;
            now.types = offer ? now.coming : std::vector<std::string>(); },
    };
    wl_data_device_add_listener(device, &deviceListener, &state);

    TestWindow wayland(client, "Wayland", 0xff0000ff);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == wayland.surface; }));
    X11 x11;
    auto const window = x11.Create("Clipboard", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Green));
    auto const clipboard = x11.Atom("CLIPBOARD");
    auto const targets = x11.Atom("TARGETS");
    auto const text = x11.Atom("UTF8_STRING");
    auto const property = x11.Atom("VITRE_TEST");

    // From X11: the window owns the clipboard while it is active.
    if (isLate) {
        std::uint32_t const mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_change_window_attributes(x11.connection, x11.screen->root, XCB_CW_EVENT_MASK, &mask);
        xcb_flush(x11.connection);
        for (int i = 0; i < 20; ++i) {
            x11.Handle();
            ::usleep(10000);
        }
    }
    xcb_set_selection_owner(x11.connection, window, clipboard, XCB_CURRENT_TIME);
    if (!isLate)
        xcb_flush(x11.connection);
    auto const answer = [&] {
        while (auto* event = xcb_poll_for_event(x11.connection)) {
            if ((event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY)
                xcb_flush(x11.connection);
            if ((event->response_type & 0x7f) == XCB_SELECTION_REQUEST) {
                auto const& request = *reinterpret_cast<xcb_selection_request_event_t*>(event);
                if (request.target == targets) {
                    xcb_atom_t const offered[] = { targets, text };
                    xcb_change_property(x11.connection, XCB_PROP_MODE_REPLACE, request.requestor, request.property, XCB_ATOM_ATOM, 32, 2, offered);
                } else {
                    xcb_change_property(x11.connection, XCB_PROP_MODE_REPLACE, request.requestor, request.property, text, 8, 8, "from X11");
                }
                xcb_selection_notify_event_t notify {};
                notify.response_type = XCB_SELECTION_NOTIFY;
                notify.time = request.time;
                notify.requestor = request.requestor;
                notify.selection = request.selection;
                notify.target = request.target;
                notify.property = request.property;
                xcb_send_event(x11.connection, 0, request.requestor, 0, reinterpret_cast<char const*>(&notify));
                xcb_flush(x11.connection);
            }
            std::free(event);
        }
    };
    for (int i = 0; i < 20; ++i) {
        answer();
        client.Sync();
        ::usleep(10000);
    }
    client.Shortcut({ KEY_LEFTALT, KEY_TAB });
    CHECK(client.WaitFor([&] {
        answer();
        return client.keyboardSurface == wayland.surface && std::ranges::find(state.types, "text/plain;charset=utf-8") != state.types.end();
    }));
    if (state.offer) {
        int ends[2];
        CHECK(::pipe2(ends, O_CLOEXEC | O_NONBLOCK) == 0);
        wl_data_offer_receive(state.offer, "text/plain;charset=utf-8", ends[1]);
        client.Sync();
        ::close(ends[1]);
        std::string got;
        CHECK(client.WaitFor([&] {
            answer();
            char buffer[64];
            if (auto const size = ::read(ends[0], buffer, sizeof buffer); size > 0)
                got.append(buffer, std::size_t(size));
            return got == "from X11";
        }));
        ::close(ends[0]);
    }

    // From Wayland
    auto* source = wl_data_device_manager_create_data_source(client.dataManager);
    static wl_data_source_listener const sourceListener = {
        .target = [](void*, wl_data_source*, char const*) {},
        .send = [](void*, wl_data_source*, char const*, int fd) {
            CHECK(::write(fd, "from Wayland", 12) == 12);
            ::close(fd); },
        .cancelled = [](void*, wl_data_source*) {},
        .dnd_drop_performed = [](void*, wl_data_source*) {},
        .dnd_finished = [](void*, wl_data_source*) {},
        .action = [](void*, wl_data_source*, std::uint32_t) {},
    };
    wl_data_source_add_listener(source, &sourceListener, nullptr);
    wl_data_source_offer(source, "text/plain;charset=utf-8");
    client.MovePointer(X + 5, Y + 5);
    client.Click(X + 5, Y + 5, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.clicks > 0; }));
    // As Wine, which only looks when it hears that something was copied
    auto const* fixes = xcb_get_extension_data(x11.connection, &xcb_xfixes_id);
    CHECK(fixes && fixes->present);
    std::free(xcb_xfixes_query_version_reply(x11.connection, xcb_xfixes_query_version(x11.connection, 5, 0), nullptr));
    xcb_xfixes_select_selection_input(x11.connection, window, clipboard, XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER);
    // An answer, so that X knows of it before the compositor tells it of the copy
    std::free(xcb_get_input_focus_reply(x11.connection, xcb_get_input_focus(x11.connection), nullptr));
    wl_data_device_set_selection(device, source, client.clickSerial);
    client.Sync();
    int heard = 0;
    auto const listen = [&] {
        while (auto* event = xcb_poll_for_event(x11.connection)) {
            heard += (event->response_type & 0x7f) == fixes->first_event + XCB_XFIXES_SELECTION_NOTIFY;
            std::free(event);
        }
        return heard > 0;
    };
    CHECK(client.WaitFor(listen)); // but it can't read it yet
    heard = 0;
    client.Shortcut({ KEY_LEFTALT, KEY_TAB });
    CHECK(client.WaitFor([&] { return client.keyboardSurface != wayland.surface; }));
    CHECK(client.WaitFor(listen)); // so it is told again
    std::string got;
    int refusals = 0;
    xcb_convert_selection(x11.connection, window, clipboard, text, property, XCB_CURRENT_TIME);
    xcb_flush(x11.connection);
    CHECK(client.WaitFor([&] {
        while (auto* event = xcb_poll_for_event(x11.connection)) {
            if ((event->response_type & 0x7f) == XCB_SELECTION_NOTIFY) {
                if (reinterpret_cast<xcb_selection_notify_event_t*>(event)->property == XCB_ATOM_NONE) {
                    ++refusals;
                } else {
                    auto* reply = xcb_get_property_reply(x11.connection, xcb_get_property(x11.connection, 1, window, property, XCB_ATOM_ANY, 0, 64), nullptr);
                    if (reply)
                        got.assign(static_cast<char const*>(xcb_get_property_value(reply)), std::size_t(xcb_get_property_value_length(reply)));
                    std::free(reply);
                }
            }
            std::free(event);
        }
        return got == "from Wayland" || refusals > 0;
    }));
    CHECK(refusals == 0 && got == "from Wayland");
}
TEST(ClipboardIsShared) { ShareTheClipboard(false); }
TEST(ClipboardIsSharedWithLateOnes) { ShareTheClipboard(true); }

// When a window of Wine closes, Wine asks for any other window of its programs to become
// active. That must not come before the one that was used last.
TEST(ClosingActivatesTheLastWindow)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    int ends[2];
    CHECK(::pipe2(ends, O_CLOEXEC) == 0);
    auto const child = ::fork();
    if (child == 0) {
        ::close(ends[1]);
        X11 other;
        auto const window = other.Create("Other", Green, 0, 0, 300, 200, false);
        for (char what = 0; ::read(ends[0], &what, 1) == 1;) {
            xcb_client_message_event_t message {};
            message.response_type = XCB_CLIENT_MESSAGE;
            message.format = 32;
            message.window = window;
            message.type = other.Atom("_NET_ACTIVE_WINDOW");
            message.data.data32[0] = 1;
            xcb_send_event(other.connection, 0, other.screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, reinterpret_cast<char const*>(&message));
            xcb_flush(other.connection);
        }
        ::_exit(0);
    }
    ::close(ends[0]);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 150, Y + 100) == Green; }));
    TestWindow mine(client, "Mine", 0xff0000ff);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == mine.surface; }));
    {
        X11 x11;
        x11.Create("Closing", 0xff00ff, 0, 0, 300, 200, false);
        CHECK(WaitForPixel(client, x11, X + 150, Y + 100, 0xff00ff));
        CHECK(client.WaitFor([&] { return client.keyboardSurface != mine.surface; }));
    }
    CHECK(client.WaitFor([&] { return client.keyboardSurface == mine.surface; }));
    CHECK(::write(ends[1], "x", 1) == 1);
    for (int i = 0; i < 30; ++i) {
        client.Sync();
        ::usleep(10000);
    }
    CHECK(client.keyboardSurface == mine.surface);
    // Later, it is the wish of somebody.
    ::usleep(1000000);
    CHECK(::write(ends[1], "x", 1) == 1);
    CHECK(client.WaitFor([&] { return client.keyboardSurface != mine.surface; }));
    ::close(ends[1]);
    ::waitpid(child, nullptr, 0);
}

// Alt goes first, so that the window gets the keyboard while Tab is still held.
TEST(AltTabLeavesNoKeyHeld)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    x11.Create("Fields", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X, Y, Green));
    TestWindow other(client, "Other", 0xff0000ff);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == other.surface; }));
    client.Key(KEY_LEFTALT, true);
    client.Key(KEY_TAB, true);
    client.Key(KEY_LEFTALT, false);
    CHECK(client.WaitFor([&] {
        auto const* window = client.Window("Fields");
        return window && window->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED);
    }));
    client.Key(KEY_TAB, false);
    ::usleep(1000000); // longer than X11 waits before it repeats a key
    client.Sync();
    x11.Handle();
    CHECK(x11.keyPresses == 0);
    client.Shortcut({ KEY_TAB });
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.keyPresses == 1; }));
}

TEST(PopupPlacesItself)
{
    Client client;
    client.StartInput();
    WaitForEmptyDesktop(client);
    X11 x11;
    x11.Create("Parent", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X, Y, Green));
    auto const popup = x11.Create("", Red, 40, 50, 60, 70, true);
    CHECK(WaitForPixel(client, x11, 40, 50, Red));
    auto const image = client.Screenshot();
    CHECK(image->At(39, 50) == Desktop);
    CHECK(image->At(99, 119) == Red);
    // Clicking it reaches it, and leaves the parent focused.
    client.Click(60, 80, BTN_LEFT);
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.buttonPresses == 1; }));
    auto const* parent = client.Window("Parent");
    CHECK(parent && parent->Has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED));
    xcb_unmap_window(x11.connection, popup);
    xcb_flush(x11.connection);
    CHECK(WaitForPixel(client, x11, 40, 50, Desktop));
}

// Programs in Wine make menus of windows that the window manager looks after:
// without a frame, for another window, and with a position.
TEST(MenusOfWineStayWhereTheyWant)
{
    Client client;
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const parent = x11.Create("Parent", Green, 0, 0, 300, 200, false);
    CHECK(WaitForPixel(client, x11, X, Y, Green));
    auto const set = [&](xcb_window_t window, char const* name, char const* type, std::vector<std::uint32_t> const& values) {
        xcb_change_property(x11.connection, XCB_PROP_MODE_REPLACE, window, x11.Atom(name), x11.Atom(type), 32, std::uint32_t(values.size()), values.data());
    };
    auto const like = [&](std::uint32_t decorations, bool hasPosition) {
        return [&, decorations, hasPosition](xcb_window_t window) {
            set(window, "_MOTIF_WM_HINTS", "_MOTIF_WM_HINTS", { 3, 0x26, decorations, 0, 0 });
            set(window, "WM_TRANSIENT_FOR", "WINDOW", { parent });
            std::vector<std::uint32_t> hints(18);
            hints[0] = (hasPosition ? 4 : 0) | 512; // PPosition, PWinGravity
            hints[17] = 10;                         // static
            set(window, "WM_NORMAL_HINTS", "WM_SIZE_HINTS", hints);
        };
    };
    auto const menu = x11.Create("", Red, 40, 50, 60, 70, false, like(0, true));
    CHECK(WaitForPixel(client, x11, 40, 50, Red));
    auto image = client.Screenshot();
    CHECK(image->At(39, 50) == Desktop && image->At(99, 119) == Red && image->At(100, 119) == Desktop);
    // It may also move while it is there.
    std::uint32_t const place[] = { 200, 90 };
    xcb_configure_window(x11.connection, menu, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, place);
    xcb_flush(x11.connection);
    CHECK(WaitForPixel(client, x11, 200, 90, Red));
    CHECK(WaitForPixel(client, x11, 40, 50, Desktop));
    xcb_unmap_window(x11.connection, menu);
    // Dialogs have a frame, and are centered on the window that they belong to.
    x11.Create("Dialog", Red, 40, 50, 60, 70, false, like(1, true));
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, Red));
    // So is what doesn't say where it wants to be.
    auto const lost = x11.Create("", 0x123456, 40, 50, 100, 90, false, like(0, false));
    CHECK(WaitForPixel(client, x11, X + 150, Y + 100, 0x123456));
    xcb_destroy_window(x11.connection, lost);
    xcb_flush(x11.connection);
}

TEST(ShapesAreCutOut)
{
    Client client;
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const cut = [&](xcb_window_t window) {
        xcb_rectangle_t const parts[] = { { 0, 0, 30, 80 }, { 30, 0, 50, 20 } };
        xcb_shape_rectangles(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED, window, 0, 0, 2, parts);
    };
    auto const splash = x11.Create("", Red, 40, 50, 80, 80, true, cut);
    CHECK(WaitForPixel(client, x11, 45, 120, Red));
    auto image = client.Screenshot();
    CHECK(image->At(115, 55) == Red);
    CHECK(image->At(71, 71) == Desktop && image->At(115, 125) == Desktop);
    // It becomes whole again while it is there, and an ordinary window works too.
    xcb_shape_mask(x11.connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, splash, 0, 0, XCB_NONE);
    xcb_clear_area(x11.connection, 0, splash, 0, 0, 80, 80);
    xcb_flush(x11.connection);
    CHECK(WaitForPixel(client, x11, 115, 125, Red));
    xcb_unmap_window(x11.connection, splash);
    x11.Create("Round", Green, 0, 0, 300, 200, false, cut);
    CHECK(WaitForPixel(client, x11, X + 5, Y + 60, Green));
    CHECK(client.Screenshot()->At(X + 200, Y + 150) != Green);
}

// Programs of Wine have no .desktop file that would tell.
TEST(WindowsBringTheirIcon)
{
    constexpr std::uint32_t Pink = 0xff00ff;
    Client client;
    WaitForEmptyDesktop(client);
    X11 x11;
    auto const set = [&](xcb_window_t window, std::uint32_t color, bool isBroken) {
        std::vector<std::uint32_t> icon { 16, 16 };
        icon.resize(2 + 256, 0xff000000 | color);
        icon.insert(icon.end(), { 0xffffffff, 7, 1 }); // more than there is
        if (isBroken)
            icon = { 0x10000, 0x10000, 1, 2, 3 };
        xcb_change_property(x11.connection, XCB_PROP_MODE_REPLACE, window, x11.Atom("_NET_WM_ICON"), XCB_ATOM_CARDINAL, 32, std::uint32_t(icon.size()), icon.data());
        xcb_flush(x11.connection);
    };
    auto const window = x11.Create("Icon", Green, 0, 0, 300, 200, false, [&](auto id) { set(id, Pink, false); });
    CHECK(WaitForPixel(client, x11, X + 8, TitleY, Pink));
    set(window, Red, false);
    CHECK(WaitForPixel(client, x11, X + 8, TitleY, Red));
    set(window, Red, true);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 8, TitleY) != Red; }));
}

int main()
{
    if (!std::getenv("DISPLAY"))
        return 77;
    return RunAll();
}
