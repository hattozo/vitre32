// SPDX-License-Identifier: BSD-2-Clause
// Glass, for which the compositor draws the scene itself. With VITRE_TEST_GLASS
// it puts a ring of it around each window: 16 pixels wide, with round corners
// and a quarter of blue. It also checks each of its pictures then, and ends at
// once if one is wrong, see SceneRenderer.
#include "TestHarness.h"

#include "TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <array>
#include <cstdlib>

#include <linux/input-event-codes.h>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

// As in TestWindowServer: where a lone 300x200 window goes, and its frame
constexpr int X = 490;
constexpr int Y = 269;
constexpr int FrameX = X - 4;
constexpr int FrameY = Y - 23;
constexpr int Ring = 16;
constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Red = 0xaa0000;

std::array<int, 3> Parts(std::uint32_t color) { return { int(color >> 16 & 0xff), int(color >> 8 & 0xff), int(color & 0xff) }; }

// How it looks through the glass if all around is the same
bool IsTinted(std::uint32_t seen, std::uint32_t behind)
{
    auto const a = Parts(seen);
    auto const b = Parts(behind);
    std::array<int, 3> const tint { 0, 0, 255 };
    for (std::size_t i = 0; i < 3; ++i) {
        if (std::abs(a[i] - (b[i] * 3 + tint[i]) / 4) > 2)
            return false;
    }
    return true;
}

void Apply(Client& client, std::vector<std::array<char const*, 3>> const& values)
{
    ConfigFile settings;
    settings.Set("Appearance", "WindowShadows", "false");
    for (auto const& [section, key, value] : values)
        settings.Set(section, key, value);
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
}

void Paint(TestWindow& window, std::uint32_t color)
{
    window.color = color;
    window.Configured();
    window.client.Sync();
}

}

TEST(TintsWhatIsBehind)
{
    Client client;
    Apply(client, {});
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return IsTinted(client.Screenshot()->At(FrameX - 8, Y + 100), Desktop); }));
    auto const image = client.Screenshot();
    // All around, but not on the window or farther away
    CHECK(IsTinted(image->At(X + 150, FrameY - 8), Desktop) && IsTinted(image->At(X + 150, Y + 200 + 4 + 8), Desktop) && IsTinted(image->At(X + 304 + 8, Y + 100), Desktop));
    CHECK(IsTinted(image->At(FrameX - 1, Y + 100), Desktop));
    CHECK(IsTinted(image->At(FrameX - Ring, Y + 100), Desktop));
    CHECK(image->At(FrameX - Ring - 1, Y + 100) == Desktop);
    CHECK(image->At(X, Y) == Green && image->At(X + 299, Y + 199) == Green);
    CHECK(!IsTinted(image->At(FrameX, Y + 100), Desktop));
    // The corners are round.
    CHECK(image->At(FrameX - Ring, FrameY - Ring) == Desktop && image->At(FrameX + 308 + Ring - 1, FrameY + 227 + Ring - 1) == Desktop);
    CHECK(IsTinted(image->At(FrameX - Ring + 4, FrameY - Ring + 4), Desktop));
}

TEST(BlursAndFollowsWhatIsBehind)
{
    Client client;
    Apply(client, {});
    TestWindow behind(client, "Behind", Green, 700, 500);
    TestWindow window(client, "Window", Red);
    CHECK(client.WaitFor([&] { return IsTinted(client.Screenshot()->At(FrameX - 8, Y + 100), Green); }));
    // Only the window behind draws, and none of it lies above the glass.
    Paint(behind, 0xffffff);
    CHECK(client.WaitFor([&] { return IsTinted(client.Screenshot()->At(FrameX - 8, Y + 100), 0xffffff); }));
    CHECK(client.Screenshot()->At(X + 5, Y + 100) == Red);

    // An edge behind it is no longer sharp.
    auto const edge = client.Screenshot();
    client.StartInput();
    client.Drag(X + 60, Y - 10, X + 60 - 250, Y - 10, BTN_LEFT);
    client.Sync();
    // Now its ring lies across the left edge of the other.
    int const left = 640 - 350;
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X - 250 + 5, Y + 100) == Red; }));
    auto const image = client.Screenshot();
    int const row = FrameY - 8;
    int between = 0;
    int steps = 0;
    for (int x = left - 30; x < left + 30; ++x) {
        auto const seen = image->At(x, row);
        between += !IsTinted(seen, 0xffffff) && !IsTinted(seen, Desktop);
        steps += seen != image->At(x + 1, row);
    }
    CHECK(between >= 6 && between <= 32 && steps >= 6); // the other has a ring, too
    CHECK(IsTinted(image->At(left + 60, row), 0xffffff));
    // Where it was, nothing of it is left.
    CHECK(image->At(FrameX - 8, Y + 100) == Red || image->At(FrameX - 8, Y + 100) == 0xffffff);
    CHECK(image->At(X + 304 + 8, Y + 100) == 0xffffff && edge->At(X + 304 + 8, Y + 100) != 0xffffff);
}

TEST(GlassAboveGlass)
{
    Client client;
    Apply(client, {});
    TestWindow first(client, "First", Green);
    TestWindow second(client, "Second", Red);
    client.Sync();
    // The second lies lower and farther right, with its ring over the first and
    // over the ring of that.
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 250, Y + 150) == Red; }));
    for (auto const color : { 0x000000u, 0xffffffu, Green }) {
        Paint(first, color);
        CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 1, Y + 100) == color; }));
    }
    CHECK(client.Screenshot()->At(FrameX - Ring - 1, Y + 100) == Desktop);
}

TEST(ScalesLikeEverythingElse)
{
    Client client;
    for (auto const* scale : { "1.25", "1.5", "2" }) {
        Apply(client, { { "Monitor HEADLESS-1", "Mode", "1920x1080@60000" }, { "Monitor HEADLESS-1", "Scale", scale } });
        CHECK(client.WaitFor([&] { return client.Screenshot()->width == 1920; }));
        TestWindow window(client, "Window", Green, 200, 100);
        double const factor = std::atof(scale);
        // The middle of the ring at the left of the window, in pixels
        auto const row = 1080 / 2;
        CHECK(client.WaitFor([&] { return client.Screenshot()->At(1920 / 2, row) == Green; }));
        auto const image = client.Screenshot();
        int x = 1920 / 2;
        while (image->At(x, row) == Green)
            --x;
        x -= int(4 * factor + 1); // the frame
        CHECK(IsTinted(image->At(x - int(8 * factor), row), Desktop));
        CHECK(image->At(x - int(16 * factor) - 3, row) == Desktop);
    }
    Apply(client, { { "Monitor HEADLESS-1", "Mode", "1280x720@60000" } });
    CHECK(client.WaitFor([&] { return client.Screenshot()->width == 1280; }));
}
