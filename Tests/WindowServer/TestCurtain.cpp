// SPDX-License-Identifier: BSD-2-Clause
// Windows Vista turns the screen dark between two of its screens. This runs with a
// made-up import, as the version would otherwise be Windows 2000.
#include "TestHarness.h"

#include "TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

using namespace Vitre;
using namespace Vitre::Test;

static constexpr std::uint32_t Green = 0x00aa00;

static void SetEdition(char const* edition)
{
    ConfigFile settings;
    settings.Set("Shell", "Edition", edition);
    CHECK(settings.Save(XdgPaths::SettingsFile()));
}

TEST(OtherVersionsHaveNone)
{
    Client client;
    SetEdition("2000");
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    vitre_shell_v1_set_curtain(client.shell, 1);
    CHECK(client.WaitFor([&] { return client.timesDark == 1; })); // at once
    CHECK(client.Screenshot()->At(640, 360) == Green);
}

TEST(TurnsDarkAndBrightAgain)
{
    Client client;
    SetEdition("Vista");
    CHECK(XdgPaths::Edition() == "Vista");
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    vitre_shell_v1_set_curtain(client.shell, 1);
    bool between = false;
    CHECK(client.WaitFor([&] {
        auto const color = client.Screenshot()->At(640, 360);
        between = between || (color != Green && color != 0);
        return client.timesDark == 1;
    }));
    CHECK(between);
    auto const dark = client.Screenshot();
    CHECK(dark->At(640, 360) == 0 && dark->At(5, 5) == 0 && dark->At(1275, 715) == 0);
    vitre_shell_v1_set_curtain(client.shell, 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    // Twice in a row, and open again before it was dark
    vitre_shell_v1_set_curtain(client.shell, 1);
    vitre_shell_v1_set_curtain(client.shell, 1);
    CHECK(client.WaitFor([&] { return client.timesDark == 3; }));
    vitre_shell_v1_set_curtain(client.shell, 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
}

// Since Windows 7, before it turns off. Seconds instead of minutes.
TEST(DimsBeforeTheScreenTurnsOff)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Window", Green);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 360) == Green; }));
    auto const green = [&] { return client.Screenshot()->At(640, 360) >> 8 & 0xff; };
    auto const wait = [&](char const* edition) {
        ConfigFile settings;
        settings.Set("Shell", "Edition", edition);
        settings.Set("Power", "ScreenOff", "4");
        CHECK(settings.Save(XdgPaths::SettingsFile()));
        client.MovePointer(100, 100);
        bool wasDim = false;
        CHECK(client.WaitFor([&] {
            auto const now = green();
            wasDim = wasDim || (now > 0x20 && now < 0x60);
            return now == 0;
        }));
        client.MovePointer(120, 100);
        CHECK(client.WaitFor([&] { return green() == 0xaa; }));
        return wasDim;
    };
    CHECK(wait("7"));
    CHECK(!wait("Vista"));
    SetEdition("Vista");
}
