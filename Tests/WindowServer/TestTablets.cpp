// SPDX-License-Identifier: BSD-2-Clause
// Drawing tablets, with the made-up one of WindowServer (TestTablet.h there).
#include "TestHarness.h"

#include "TestClient.h"

#include "tablet-v2-client-protocol.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <cmath>
#include <fstream>
#include <linux/input-event-codes.h>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

constexpr int X = 490; // as in TestWindowServer
constexpr int Y = 269;
constexpr int TitleY = Y - 10;
constexpr std::uint32_t Green = 0x00aa00;

struct Pen {
    Client& client;
    std::ofstream pipe { std::string(std::getenv("XDG_RUNTIME_DIR")) + '/' + std::getenv("VITRE_TEST_TABLET") };

    void Do(std::string const& line)
    {
        pipe << line << std::endl;
        ::usleep(20000); // the pipe and the connection are not in order
        client.Sync();
    }
    void Move(int x, int y, double pressure = 0) { Do("move " + std::to_string(x) + ' ' + std::to_string(y) + ' ' + std::to_string(pressure)); }
};

// What a program that knows pens hears
struct Listener {
    zwp_tablet_manager_v2* manager { nullptr };
    wl_surface* surface { nullptr };
    zwp_tablet_tool_v2* tool { nullptr };
    double x { 0 };
    double y { 0 };
    int pressure { 0 };
    bool isDown { false };
    std::uint32_t downSerial { 0 };
    std::uint32_t button { 0 };
    wl_surface* padSurface { nullptr };
    int padButtons { 0 };

    explicit Listener(Client& client)
    {
        static wl_registry_listener const registry = {
            .global = [](void* data, wl_registry* r, std::uint32_t name, char const* interface, std::uint32_t) {
                if (std::string_view(interface) == zwp_tablet_manager_v2_interface.name)
                    static_cast<Listener*>(data)->manager = static_cast<zwp_tablet_manager_v2*>(wl_registry_bind(r, name, &zwp_tablet_manager_v2_interface, 1));
            },
            .global_remove = [](void*, wl_registry*, std::uint32_t) {},
        };
        wl_registry_add_listener(wl_display_get_registry(client.display), &registry, this);
        client.Sync();
        CHECK(manager);
        static zwp_tablet_tool_v2_listener const toolEvents = {
            .type = [](void*, zwp_tablet_tool_v2*, std::uint32_t) {},
            .hardware_serial = [](void*, zwp_tablet_tool_v2*, std::uint32_t, std::uint32_t) {},
            .hardware_id_wacom = [](void*, zwp_tablet_tool_v2*, std::uint32_t, std::uint32_t) {},
            .capability = [](void*, zwp_tablet_tool_v2*, std::uint32_t) {},
            .done = [](void*, zwp_tablet_tool_v2*) {},
            .removed = [](void*, zwp_tablet_tool_v2*) {},
            .proximity_in = [](void* data, zwp_tablet_tool_v2*, std::uint32_t, zwp_tablet_v2*, wl_surface* surface) { static_cast<Listener*>(data)->surface = surface; },
            .proximity_out = [](void* data, zwp_tablet_tool_v2*) { static_cast<Listener*>(data)->surface = nullptr; },
            .down = [](void* data, zwp_tablet_tool_v2*, std::uint32_t serial) {
                static_cast<Listener*>(data)->isDown = true;
                static_cast<Listener*>(data)->downSerial = serial; },
            .up = [](void* data, zwp_tablet_tool_v2*) { static_cast<Listener*>(data)->isDown = false; },
            .motion = [](void* data, zwp_tablet_tool_v2*, wl_fixed_t x, wl_fixed_t y) {
                static_cast<Listener*>(data)->x = wl_fixed_to_double(x);
                static_cast<Listener*>(data)->y = wl_fixed_to_double(y); },
            .pressure = [](void* data, zwp_tablet_tool_v2*, std::uint32_t pressure) { static_cast<Listener*>(data)->pressure = int(pressure); },
            .distance = [](void*, zwp_tablet_tool_v2*, std::uint32_t) {},
            .tilt = [](void*, zwp_tablet_tool_v2*, wl_fixed_t, wl_fixed_t) {},
            .rotation = [](void*, zwp_tablet_tool_v2*, wl_fixed_t) {},
            .slider = [](void*, zwp_tablet_tool_v2*, std::int32_t) {},
            .wheel = [](void*, zwp_tablet_tool_v2*, wl_fixed_t, std::int32_t) {},
            .button = [](void* data, zwp_tablet_tool_v2*, std::uint32_t, std::uint32_t button, std::uint32_t state) { static_cast<Listener*>(data)->button = state ? button : 0; },
            .frame = [](void*, zwp_tablet_tool_v2*, std::uint32_t) {},
        };
        static zwp_tablet_pad_v2_listener const padEvents = {
            .group = [](void*, zwp_tablet_pad_v2*, zwp_tablet_pad_group_v2*) {},
            .path = [](void*, zwp_tablet_pad_v2*, char const*) {},
            .buttons = [](void*, zwp_tablet_pad_v2*, std::uint32_t) {},
            .done = [](void*, zwp_tablet_pad_v2*) {},
            .button = [](void* data, zwp_tablet_pad_v2*, std::uint32_t, std::uint32_t, std::uint32_t state) { static_cast<Listener*>(data)->padButtons += int(state); },
            .enter = [](void* data, zwp_tablet_pad_v2*, std::uint32_t, zwp_tablet_v2*, wl_surface* surface) { static_cast<Listener*>(data)->padSurface = surface; },
            .leave = [](void* data, zwp_tablet_pad_v2*, std::uint32_t, wl_surface*) { static_cast<Listener*>(data)->padSurface = nullptr; },
            .removed = [](void*, zwp_tablet_pad_v2*) {},
        };
        static zwp_tablet_seat_v2_listener const seat = {
            .tablet_added = [](void*, zwp_tablet_seat_v2*, zwp_tablet_v2*) {},
            .tool_added = [](void* data, zwp_tablet_seat_v2*, zwp_tablet_tool_v2* tool) {
                static_cast<Listener*>(data)->tool = tool;
                zwp_tablet_tool_v2_add_listener(tool, &toolEvents, data); },
            .pad_added = [](void* data, zwp_tablet_seat_v2*, zwp_tablet_pad_v2* pad) { zwp_tablet_pad_v2_add_listener(pad, &padEvents, data); },
        };
        zwp_tablet_seat_v2_add_listener(zwp_tablet_manager_v2_get_tablet_seat(manager, client.seat), &seat, this);
        client.Sync();
    }
};

}

namespace {

// Writes [Tablet] and waits until the compositor has read it.
void Choose(Client& client, std::initializer_list<std::pair<char const*, char const*>> values)
{
    ConfigFile settings;
    for (auto const& [key, value] : values)
        settings.Set("Tablet", key, value);
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
}

}

TEST(PensAreMiceForOtherPrograms)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Plain", Green);
    client.MovePointer(5, 5);
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return client.pointerSurface == window.surface && std::abs(client.pointerX - 40) < 0.1 && std::abs(client.pointerY - 30) < 0.1; }));
    pen.Do("tip 1");
    CHECK(client.WaitFor([&] { return client.clicks == 1; }));
    pen.Do("tip 0");
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 1");
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 0");
    CHECK(client.WaitFor([&] { return client.clicks == 2; }));

    // Its title moves the window.
    auto const before = client.Screenshot();
    CHECK(before->At(X + 5, Y + 5) == Green);
    pen.Move(X + 100, TitleY);
    pen.Do("tip 1");
    pen.Move(X + 60, TitleY + 80);
    pen.Move(X, TitleY + 120);
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X - 95, Y + 125) == Green; }));
    pen.Do("out");
}

TEST(ProgramsThatKnowPensGetThem)
{
    Client client;
    client.StartInput();
    Choose(client, { { "Programs", "All" } });
    Listener listener(client);
    TestWindow window(client, "Pen", Green);
    client.MovePointer(X + 10, Y + 10);
    CHECK(client.WaitFor([&] { return client.pointerSurface == window.surface; }));
    CHECK(client.WaitFor([&] { return listener.padSurface == window.surface; }));
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface && !client.pointerSurface; }));
    CHECK(std::abs(listener.x - 40) < 0.1 && std::abs(listener.y - 30) < 0.1);
    pen.Do("tip 1");
    pen.Move(X + 41, Y + 30, 0.5);
    CHECK(client.WaitFor([&] { return listener.isDown && std::abs(listener.pressure - 32767) < 3; }));
    // It stays there while it is down.
    pen.Move(X - 100, Y + 30, 0.5);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface && std::abs(listener.x + 100) < 0.1; }));
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return !listener.isDown; }));
    pen.Move(X - 100, Y + 30);
    CHECK(client.WaitFor([&] { return !listener.surface; }));
    pen.Move(X + 40, Y + 30);
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 1");
    CHECK(client.WaitFor([&] { return listener.button == BTN_STYLUS; }));
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 0");
    pen.Do("key 2 1");
    pen.Do("key 2 0");
    CHECK(client.WaitFor([&] { return listener.padButtons == 1; }));
    CHECK(client.clicks == 0);

    // The mouse takes over, and the pen again.
    client.MovePointerBy(3, 0);
    CHECK(client.WaitFor([&] { return !listener.surface && client.pointerSurface == window.surface; }));
    pen.Move(X + 50, Y + 30);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface && !client.pointerSurface; }));
    pen.Do("out");
    CHECK(client.WaitFor([&] { return !listener.surface && client.pointerSurface == window.surface; }));

    // Some drivers move a mouse as well. What is drawn still belongs to the pen.
    pen.Do("in");
    pen.Move(X + 50, Y + 30, 0.25);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface; }));
    client.MovePointerBy(3, 0);
    CHECK(client.WaitFor([&] { return !listener.surface; }));
    listener.pressure = 0;
    int const clicks = client.clicks;
    pen.Do("tip 1");
    CHECK(client.WaitFor([&] { return listener.isDown && listener.surface == window.surface && std::abs(listener.pressure - 16384) < 3; }));
    client.MovePointerBy(3, 0);
    pen.Move(X + 60, Y + 30, 0.5);
    CHECK(client.WaitFor([&] { return listener.isDown && std::abs(listener.pressure - 32767) < 3; }));
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return !listener.isDown; }));
    CHECK(client.clicks == clicks);
    pen.Do("out");

    // A window that goes away below the pen
    {
        TestWindow other(client, "Other", Green, 500, 400);
        pen.Do("in");
        pen.Move(X - 50, Y + 30);
        pen.Do("tip 1");
        CHECK(client.WaitFor([&] { return listener.surface == other.surface && listener.isDown; }));
    }
    pen.Do("tip 0");
    pen.Move(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface; }));
    pen.Do("out");
}

// Most of them only make a poor mouse of it, so by default only those for drawing get it.
TEST(OtherProgramsGetAMouse)
{
    Client client;
    client.StartInput();
    Choose(client, {});
    Listener listener(client);
    TestWindow window(client, "Browser", Green);
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 40, Y + 30);
    CHECK(client.WaitFor([&] { return client.pointerSurface == window.surface; }));
    CHECK(!listener.surface);
    xdg_toplevel_set_app_id(window.toplevel, "org.kde.krita");
    client.Sync();
    pen.Move(X + 42, Y + 30);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface; }));
    pen.Do("out");
}

// Programs with a title of their own, such as those of GNOME
TEST(ProgramsMoveTheirWindowsWithAPen)
{
    Client client;
    client.StartInput();
    Choose(client, { { "Programs", "All" } });
    Listener listener(client);
    TestWindow window(client, "Own", Green, 300, 200, false);
    auto const place = [&] {
        auto const picture = client.Screenshot();
        for (int y = 0; y < picture->height; ++y) {
            for (int x = 0; x < picture->width; ++x) {
                if (picture->At(x, y) == Green)
                    return std::pair { x, y };
            }
        }
        return std::pair { -1, -1 };
    };
    auto const [x, y] = place();
    CHECK(x >= 0);
    Pen pen { client };
    pen.Do("in");
    pen.Move(x + 40, y + 30);
    pen.Do("tip 1");
    CHECK(client.WaitFor([&] { return listener.isDown; }));
    xdg_toplevel_move(window.toplevel, client.seat, listener.downSerial);
    client.Sync();
    CHECK(client.WaitFor([&] { return !listener.isDown && !listener.surface; }));
    pen.Move(x + 60, y + 30);
    pen.Move(x + 100, y + 70);
    CHECK(client.WaitFor([&] { return place() == std::pair { x + 60, y + 40 }; }));
    pen.Do("tip 0");
    pen.Move(x + 140, y + 70);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface; }));
    CHECK(place() == (std::pair { x + 60, y + 40 }));
    pen.Do("out");
}

TEST(ProgramsDragWithAPen)
{
    Client client;
    client.StartInput();
    Choose(client, { { "Programs", "All" } });
    Listener listener(client);
    TestWindow window(client, "Drag", Green);
    static double at = -1;
    static bool dropped = false;
    static wl_data_device_listener const events = {
        .data_offer = [](void*, wl_data_device*, wl_data_offer*) {},
        .enter = [](void*, wl_data_device*, std::uint32_t serial, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer* offer) {
            wl_data_offer_accept(offer, serial, "text/plain");
            wl_data_offer_set_actions(offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY); },
        .leave = [](void*, wl_data_device*) {},
        .motion = [](void*, wl_data_device*, std::uint32_t, wl_fixed_t x, wl_fixed_t) { at = wl_fixed_to_double(x); },
        .drop = [](void*, wl_data_device*) { dropped = true; },
        .selection = [](void*, wl_data_device*, wl_data_offer*) {},
    };
    auto* device = wl_data_device_manager_get_data_device(client.dataManager, client.seat);
    wl_data_device_add_listener(device, &events, nullptr);
    static wl_data_source_listener const sourceEvents = {
        .target = [](void*, wl_data_source*, char const*) {},
        .send = [](void*, wl_data_source*, char const*, int fd) { ::close(fd); },
        .cancelled = [](void*, wl_data_source*) {},
        .dnd_drop_performed = [](void*, wl_data_source*) {},
        .dnd_finished = [](void*, wl_data_source*) {},
        .action = [](void*, wl_data_source*, std::uint32_t) {},
    };
    auto* source = wl_data_device_manager_create_data_source(client.dataManager);
    wl_data_source_add_listener(source, &sourceEvents, nullptr);
    wl_data_source_offer(source, "text/plain");
    wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 40, Y + 30);
    pen.Do("tip 1");
    CHECK(client.WaitFor([&] { return listener.isDown; }));
    wl_data_device_start_drag(device, source, window.surface, nullptr, listener.downSerial);
    client.Sync();
    pen.Move(X + 60, Y + 30);
    pen.Move(X + 90, Y + 30);
    CHECK(client.WaitFor([&] { return std::abs(at - 90) < 0.1; }));
    CHECK(!dropped);
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return dropped; }));
    pen.Move(X + 50, Y + 30);
    CHECK(client.WaitFor([&] { return listener.surface == window.surface; }));
    pen.Do("out");
}

namespace {

int lastButton = 0;
double scrolled = 0;

// The buttons themselves, which the client only counts
void WatchButtons(Client& client)
{
    static wl_pointer_listener const events = {
        .enter = [](void*, wl_pointer*, std::uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t) {},
        .leave = [](void*, wl_pointer*, std::uint32_t, wl_surface*) {},
        .motion = [](void*, wl_pointer*, std::uint32_t, wl_fixed_t, wl_fixed_t) {},
        .button = [](void*, wl_pointer*, std::uint32_t, std::uint32_t, std::uint32_t button, std::uint32_t state) {
            if (state == WL_POINTER_BUTTON_STATE_PRESSED)
                lastButton = int(button); },
        .axis = [](void*, wl_pointer*, std::uint32_t, std::uint32_t, wl_fixed_t by) { scrolled += wl_fixed_to_double(by); },
        .frame = [](void*, wl_pointer*) {},
        .axis_source = [](void*, wl_pointer*, std::uint32_t) {},
        .axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
        .axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {},
        .axis_value120 = nullptr,
        .axis_relative_direction = nullptr,
    };
    wl_pointer_add_listener(wl_seat_get_pointer(client.seat), &events, nullptr);
    lastButton = 0;
    scrolled = 0;
    client.Sync();
}

}

TEST(ButtonsOfPensAreChosen)
{
    Client client;
    client.StartInput();
    WatchButtons(client);
    TestWindow window(client, "Buttons", Green);
    Choose(client, { { "LowerButton", "MiddleClick" }, { "UpperButton", "Scroll" } });
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 40, Y + 30);
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 1");
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 0");
    CHECK(client.WaitFor([&] { return lastButton == BTN_MIDDLE; }));
    pen.Do("button " + std::to_string(BTN_STYLUS2) + " 1");
    pen.Move(X + 40, Y + 60);
    pen.Do("button " + std::to_string(BTN_STYLUS2) + " 0");
    CHECK(client.WaitFor([&] { return std::abs(scrolled + 30) < 0.5; }));
    Choose(client, { { "LowerButton", "Nothing" } });
    int const before = client.clicks;
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 1");
    pen.Do("button " + std::to_string(BTN_STYLUS) + " 0");
    client.Sync();
    CHECK(client.clicks == before);
    pen.Do("out");
    Choose(client, {});
}

TEST(TabletsReachWhatIsChosen)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Reach", Green);
    auto const isAt = [&](int x, int y) { return client.WaitFor([&] { return client.pointerSurface == window.surface && std::abs(client.pointerX - x) < 0.6 && std::abs(client.pointerY - y) < 0.6; }); };
    Pen pen { client };
    Choose(client, { { "LeftHanded", "true" } });
    pen.Do("in");
    pen.Move(1280 - X - 40, 720 - Y - 30);
    CHECK(isAt(40, 30));
    // Only the left half of it
    Choose(client, { { "Right", "50" } });
    pen.Move((X + 50) / 2, Y + 30);
    CHECK(isAt(50, 30));
    // As a mouse, it begins where the pointer is.
    Choose(client, { { "MouseMode", "true" } });
    pen.Do("out");
    pen.Do("in");
    pen.Move(100, 100);
    pen.Move(110, 105);
    CHECK(isAt(60, 35));
    pen.Do("out");
    Choose(client, {});
}

TEST(PensWaitForFlicksAndForBeingHeld)
{
    Client client;
    client.StartInput();
    WatchButtons(client);
    TestWindow window(client, "Flicks", Green);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
    Choose(client, { { "PressAndHold", "true" }, { "HoldSpeed", "0" }, { "Flicks", "true" } });
    Pen pen { client };
    pen.Do("in");
    pen.Move(X + 100, Y + 100);
    int before = client.clicks;
    pen.Do("tip 1");
    CHECK(client.clicks == before); // not yet
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return client.clicks == before + 1 && lastButton == BTN_LEFT; }));
    pen.Do("wait 1000");
    pen.Do("tip 1");
    ::usleep(450000);
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return client.clicks == before + 2 && lastButton == BTN_RIGHT; }));
    // Quickly down, and back
    pen.Do("wait 1000");
    scrolled = 0;
    pen.Do("tip 1");
    pen.Move(X + 101, Y + 130);
    pen.Move(X + 101, Y + 160);
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return scrolled > 50; }));
    CHECK(client.clicks == before + 2);
    client.keys.clear();
    pen.Move(X + 200, Y + 100);
    pen.Do("wait 1000");
    pen.Do("tip 1");
    pen.Move(X + 140, Y + 100);
    pen.Do("tip 0");
    CHECK(client.WaitFor([&] { return client.keys == std::vector<std::uint32_t> { KEY_LEFT }; }));
    // Slowly, it drags from where it began.
    before = client.clicks;
    pen.Move(X + 100, Y + 100);
    pen.Do("wait 1000");
    pen.Do("tip 1");
    pen.Do("wait 500");
    pen.Move(X + 150, Y + 100);
    pen.Do("wait 200"); // to catch up
    pen.Move(X + 150, Y + 100);
    CHECK(client.WaitFor([&] { return client.clicks == before + 1 && std::abs(client.pointerX - 150) < 0.6; }));
    pen.Do("tip 0");
    pen.Do("out");
    Choose(client, {});
}
