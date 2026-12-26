// SPDX-License-Identifier: BSD-2-Clause
// Frames as in Windows Vista, with the plain glass in Tests/Data: half of it is
// blue. The compositor checks each of its pictures meanwhile, see SceneRenderer.
#include "TestHarness.h"

#include "TestClient.h"

#include <linux/input-event-codes.h>

#include <array>
#include <unistd.h>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Green = 0x00aa00;
// Where a lone window of 300x200 goes, in the middle of the space of 1280x720
constexpr int Width = 300 + 2 * 8;
constexpr int Height = 200 + 28 + 8;
constexpr int Left = (1280 - Width) / 2;
constexpr int Top = (720 - Height) / 2;
constexpr int X = Left + 8;
constexpr int Y = Top + 28;
// The middle of each button
constexpr int Close = Left + Width - 28;
constexpr int Maximize = Left + Width - 62;
constexpr int Buttons = Top + 4;

bool IsNear(std::uint32_t a, std::uint32_t b, int by = 3)
{
    for (int shift : { 0, 8, 16 }) {
        if (std::abs(int(a >> shift & 255) - int(b >> shift & 255)) > by)
            return false;
    }
    return true;
}

std::uint32_t Tinted(std::uint32_t behind, double part)
{
    std::uint32_t result = 0;
    for (int shift : { 0, 8, 16 })
        result |= std::uint32_t((behind >> shift & 255) * (1 - part) + (shift == 0 ? 255 : 0) * part + 0.5) << shift;
    return result;
}

}

TEST(FramesAreMadeOfGlass)
{
    Client client;
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y) == Green; }));
    CHECK(client.WaitFor([&] { return IsNear(client.Screenshot()->At(Left + 4, Y + 100), Tinted(Desktop, 128 / 255.0)); }));
    auto const image = client.Screenshot();
    // The outline, and the content right behind it
    CHECK(image->At(Left, Y + 100) == 0 && image->At(Left + 1, Y + 100) == 0xffffff && image->At(Left + 7, Y + 100) == 0);
    CHECK(image->At(Left + Width - 1, Y + 100) == 0 && image->At(Left + Width - 2, Y + 100) == 0xffffff && image->At(Left + Width - 8, Y + 100) == 0);
    CHECK(image->At(X + 150, Top) == 0 && image->At(X + 150, Top + 1) == 0xffffff && image->At(X + 150, Y - 1) == 0);
    CHECK(image->At(X + 299, Y + 199) == Green && image->At(X + 150, Top + Height - 1) == 0);
    // A shadow all around, darker near the window
    auto const blue = [&](int x, int y) { return int(image->At(x, y) & 255); };
    CHECK(blue(Left - 1, Y + 100) < blue(Left - 8, Y + 100) && blue(Left - 8, Y + 100) < 0xa5 && image->At(Left - 15, Y + 100) == Desktop);
    CHECK(blue(Left + Width, Y + 100) < blue(Left + Width + 10, Y + 100) && image->At(Left + Width + 20, Y + 100) == Desktop);
    CHECK(blue(X + 150, Top - 1) < 0xa5 && image->At(X + 150, Top - 15) == Desktop && blue(X + 150, Top + Height) < 0xa5);

    // Without the focus there is less of the tint.
    TestWindow other(client, "Other", Green, 100, 50);
    CHECK(client.WaitFor([&] { return IsNear(client.Screenshot()->At(Left + 4, Y + 100), Tinted(Desktop, 64 / 255.0)); }));
}

// As in Explorer
TEST(GlassGoesOnIntoTheWindow)
{
    Client client;
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y) == Green && client.Screenshot()->At(Left + 7, Y + 20) == 0; }));
    vitre_shell_v1_set_glass(client.shell, window.surface, VITRE_SHELL_V1_GLASS_WINDOW, 0, 0, 1, 40, 0, 0);
    wl_surface_commit(window.surface);
    // The line around the content begins lower, and the content stays.
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 7, Y + 20) != 0; }));
    CHECK(client.Screenshot()->At(Left + 7, Y + 100) == 0 && client.Screenshot()->At(X, Y) == Green);
    vitre_shell_v1_set_glass(client.shell, window.surface, VITRE_SHELL_V1_GLASS_WINDOW, 0, 0, 0, 0, 0, 0);
    wl_surface_commit(window.surface);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 7, Y + 20) == 0; }));
}

TEST(ButtonsLightUpSlowly)
{
    Client client;
    client.StartInput();
    client.MovePointer(10, 10);
    TestWindow window(client, "Window", Green);
    auto const seen = [&](int x, int y) { return client.Screenshot()->At(x, y); };
    constexpr std::uint32_t normal = 0xb43c3c;
    constexpr std::uint32_t hot = 0xff3c00;
    int const beside = Close - 14; // the glyph is white
    // Not while the window is still opening, when the color only passes by
    int still = 0;
    std::uint32_t above = 0;
    CHECK(client.WaitFor([&] {
        ::usleep(20000);
        auto const now = seen(Close, Top - 4);
        still = now == above && IsNear(seen(beside, Buttons), normal) ? still + 1 : 0;
        above = now;
        return still >= 5;
    }));
    client.MovePointer(Close, Buttons);
    bool between = false;
    CHECK(client.WaitFor([&] {
        auto const now = seen(beside, Buttons);
        between = between || (!IsNear(now, normal) && !IsNear(now, hot));
        return IsNear(now, hot);
    }));
    CHECK(between);
    // The light goes beyond the frame, but not to the other button.
    CHECK((seen(Close, Top - 4) >> 16) > (above >> 16) + 30);
    CHECK(IsNear(seen(Maximize - 8, Buttons), 0x787878));
    client.Button(BTN_LEFT, true);
    CHECK(client.WaitFor([&] { return IsNear(seen(beside, Buttons), 0x781e00); }));
    client.MovePointer(10, 10);
    client.Button(BTN_LEFT, false);
    CHECK(client.WaitFor([&] { return IsNear(seen(beside, Buttons), normal) && IsNear(seen(Close, Top - 4), above); }));
}

TEST(MaximizedWindowsAreDark)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X, Y) == Green; }));
    client.Click(Maximize, Buttons, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(2, 300) == Green; }));
    client.MovePointer(640, 400);
    CHECK(client.WaitFor([&] { return IsNear(client.Screenshot()->At(600, 10), 0x000040); }));
    auto const image = client.Screenshot();
    CHECK(image->At(0, 20) == Green && image->At(1279, 20) == Green && image->At(0, 19) != Green);
    CHECK(IsNear(image->At(1280 - 44, 8), 0xb43c3c)); // the button that closes
}
