// SPDX-License-Identifier: BSD-2-Clause
// Makes a snip with the Snipping Tool as a user would.
#include "TestHarness.h"
#include "WindowServer/TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <csignal>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Vitre::Test;

static constexpr std::uint32_t Green = 0x00aa00;

TEST(SnipsWhatIsDragged)
{
    Vitre::ConfigFile settings;
    settings.Set("SnippingTool", "AskedAboutQuickLaunch", "true");
    settings.Set("SnippingTool", "ShowInk", "false");
    CHECK(settings.Save(Vitre::XdgPaths::SettingsFile()));
    Client client;
    client.StartInput();
    TestWindow window(client, "Subject", Green);
    // It is in the middle.
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(500, 270) == Green; }));
    pid_t const tool = ::fork();
    if (tool == 0) {
        ::execl(std::getenv("VITRE_SHOT"), "Shot", "--snip", nullptr);
        ::_exit(1);
    }
    // At once, all is white but the small window.
    auto const isVeiled = [&] {
        auto const color = client.Screenshot()->At(500, 270);
        return color != Green && (color >> 8 & 0xff) > 200 && (color & 0xff) > 130;
    };
    CHECK(client.WaitFor([&] { return client.Window("Snipping Tool") && isVeiled(); }));
    CHECK(client.WaitFor([&] {
        client.areas.clear();
        client.areasAreDone = false;
        vitre_shell_v1_find_windows(client.shell);
        return client.WaitFor([&] { return client.areasAreDone; });
    }));
    CHECK(client.areas.empty()); // this program's own window doesn't count, nor what is above all
    // Beside that window, which gets out of the way
    client.MovePointer(495, 265);
    client.Button(BTN_LEFT, true);
    client.MovePointer(520, 280);
    client.MovePointer(555, 285);
    CHECK(client.WaitFor([&] { return !client.Window("Snipping Tool") && client.Screenshot()->At(530, 275) == Green; }));
    CHECK(isVeiled() || client.Screenshot()->At(500, 270) == Green);
    CHECK(client.Screenshot()->At(600, 300) != Green); // what isn't chosen stays white
    client.Button(BTN_LEFT, false);
    // The snip is where it was, in a window with white around it.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return client.Window("Snipping Tool") && image->At(500, 270) == Green && image->At(550, 280) == Green && image->At(570, 300) == 0xffffff;
    }));
    // A new one, and nothing after all
    client.Shortcut({ KEY_LEFTCTRL, KEY_N });
    CHECK(client.WaitFor([&] { return client.Window("Snipping Tool") && isVeiled(); }));
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(500, 270) == Green; }));
    CHECK(client.Window("Snipping Tool"));
    ::kill(tool, SIGTERM);
    ::waitpid(tool, nullptr, 0);
}
