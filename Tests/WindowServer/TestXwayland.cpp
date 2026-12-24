// SPDX-License-Identifier: BSD-2-Clause
// Opens X11 windows in a headless WindowServer. Skipped without Xwayland.
#define VITRE32_TEST_OWN_MAIN
#include "TestHarness.h"

#include "TestClient.h"

#include <linux/input-event-codes.h>
#include <xcb/xcb.h>

using namespace Vitre32::Test;

namespace {

// As in TestWindowServer: where a lone 300x200 window goes.
constexpr int X = 490;
constexpr int Y = 270;
constexpr int TitleY = Y - 10;
constexpr int CloseX = X + 300 - 2 - 7;
constexpr std::uint32_t Desktop = 0x505050;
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

    xcb_window_t Create(std::string const& title, std::uint32_t color, int left, int top, int w, int h, bool popup)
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
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.width == 1280 && x11.height == 700; }));
    client.Shortcut({ KEY_LEFTMETA, KEY_UP });
    CHECK(client.WaitFor([&] { x11.Handle(); return x11.width == 350 && x11.height == 200; }));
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

int main()
{
    if (!std::getenv("DISPLAY"))
        return 77;
    return RunAll();
}
