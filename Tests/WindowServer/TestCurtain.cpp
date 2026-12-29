// SPDX-License-Identifier: BSD-2-Clause
// Windows Vista turns the screen dark between two of its screens. This runs with a
// made-up import, as the version would otherwise be Windows 2000.
#include "TestHarness.h"

#include "TestClient.h"

#include <unistd.h>
#include <sys/wait.h>
#include <linux/input-event-codes.h>
#include <csignal>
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

// Since Vista, a program that doesn't respond turns white once the user clicks into its window,
// and not before.
TEST(TurnsWhiteWhereTheUserClicks)
{
    SetEdition("Vista");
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
    static constexpr int X = 640 - 150, Y = 360 - 100;
    CHECK(client.WaitFor([&] { return client.Window("Stuck") && client.Screenshot()->At(X + 50, Y + 50) == Green; }));
    ::kill(other, SIGSTOP);
    client.Shortcut({ KEY_A }); // typing isn't clicking
    for (int i = 0; i < 100 && !client.Window("Stuck (Not Responding)"); ++i) {
        client.Sync();
        ::usleep(100000);
    }
    CHECK(client.Window("Stuck (Not Responding)"));
    ::usleep(1800000);
    CHECK(client.Screenshot()->At(X + 50, Y + 50) == Green);
    client.Click(X + 100, Y + 100, BTN_LEFT);
    CHECK(client.WaitFor([&] {
        auto const color = client.Screenshot()->At(X + 50, Y + 50);
        return (color & 0xff) > 140 && (color >> 16 & 0xff) > 140;
    }));
    ::kill(other, SIGCONT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(X + 50, Y + 50) == Green; }));
    ::kill(other, SIGKILL);
    ::waitpid(other, nullptr, 0);
    CHECK(client.WaitFor([&] { return !client.Window("Stuck") && !client.Window("Stuck (Not Responding)"); }));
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
