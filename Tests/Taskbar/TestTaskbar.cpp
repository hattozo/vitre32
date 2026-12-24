// SPDX-License-Identifier: BSD-2-Clause
// Runs the real desktop session, and uses it as a person would:
//   TestTaskbar path/to/SessionManager
#define SERENE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <csignal>
#include <filesystem>
#include <fstream>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Serene::Test;
namespace fs = std::filesystem;

namespace {

constexpr int PanelTop = 720 - 28;
constexpr std::uint32_t Desktop = 0x505050;
constexpr std::uint32_t Panel = 0xd4d0c8;
constexpr std::uint32_t Green = 0x00aa00;
fs::path s_directory;
pid_t s_session { -1 };

bool WaitForPixel(Client& client, int x, int y, std::uint32_t color)
{
    return client.WaitFor([&] { return client.Screenshot()->At(x, y) == color; });
}

// The left border of the start menu, just above the panel.
bool MenuIsOpen(Client& client) { return client.Screenshot()->At(3, PanelTop - 5) == 0x000000; }

}

TEST(PanelAppears)
{
    Client client;
    CHECK(WaitForPixel(client, 500, 700, Panel));
    auto const image = client.Screenshot();
    CHECK(image->At(500, PanelTop - 1) == Desktop);
    CHECK(image->At(500, PanelTop + 1) == 0xffffff);
}

TEST(DesktopIconLaunchesProgram)
{
    Client client;
    client.StartInput();
    // "Home" comes first, so the launcher is in the second cell.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        for (int y = 88; y < 120; ++y) {
            for (int x = 24; x < 56; ++x) {
                if (image->At(x, y) != Desktop)
                    return true;
            }
        }
        return false;
    }));
    client.time += 1000;
    client.MovePointer(40, 104);
    for (bool down : { true, false, true, false })
        client.Button(BTN_LEFT, down);
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "desktop-launched"); }));
}

TEST(StartMenuOpensAbovePanel)
{
    Client client;
    client.StartInput();
    client.Click(40, 706, BTN_LEFT);
    CHECK(client.WaitFor([&] { return MenuIsOpen(client); }));
    // The panel stays visible below it.
    CHECK(client.Screenshot()->At(500, 700) == Panel);
    CHECK(client.Screenshot()->At(100, 717) == Panel);
    // Clicking elsewhere closes it.
    client.Click(640, 300, BTN_LEFT);
    CHECK(client.WaitFor([&] { return !MenuIsOpen(client); }));
}

TEST(StartMenuLaunchesProgramByKeyboard)
{
    Client client;
    client.StartInput();
    client.Shortcut({ KEY_LEFTMETA });
    CHECK(client.WaitFor([&] { return MenuIsOpen(client); }));
    // Down to "About", down to "Utilities", which holds the only program.
    for (auto key : { KEY_DOWN, KEY_DOWN, KEY_RIGHT, KEY_ENTER }) {
        client.Shortcut({ std::uint32_t(key) });
        ::usleep(150000);
    }
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "launched"); }));
    CHECK(client.WaitFor([&] { return !MenuIsOpen(client); }));
}

TEST(WindowButtonMinimizesAndRestores)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "A Window", Green);
    CHECK(WaitForPixel(client, 640, 400, Green));
    // Next to the start button, as there are no quick launch programs. The
    // active window's button is pushed in: its corner is dark.
    int left = 0;
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        for (left = 75; left < 120; ++left) {
            if (image->At(left, 700) == 0x404040 && image->At(left + 1, 700) == 0x808080)
                return true;
        }
        return false;
    }));
    client.Click(left + 40, 706, BTN_LEFT);
    CHECK(WaitForPixel(client, 640, 400, Desktop));
    CHECK(WaitForPixel(client, left, 700, 0xffffff));
    client.Click(left + 40, 706, BTN_LEFT);
    CHECK(WaitForPixel(client, 640, 400, Green));
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
}

TEST(TaskbarSurvivesScreenChange)
{
    {
        Client client;
        CHECK(WaitForPixel(client, 500, 700, Panel));
    }
    // The compositor is the parent of this process.
    ::kill(::getppid(), SIGUSR1);
    ::usleep(800000);
    Client client;
    CHECK(WaitForPixel(client, 500, 700, Panel));
    client.StartInput();
    client.Click(40, 706, BTN_LEFT);
    CHECK(client.WaitFor([&] { return MenuIsOpen(client); }));
    client.Click(640, 300, BTN_LEFT);
    CHECK(client.WaitFor([&] { return !MenuIsOpen(client); }));
}

TEST(CrashedTaskbarComesBack)
{
    Client client;
    CHECK(std::system(("pkill -KILL -x -P " + std::to_string(s_session) + " Taskbar").c_str()) == 0);
    CHECK(WaitForPixel(client, 500, 700, Desktop));
    CHECK(WaitForPixel(client, 500, 700, Panel));
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    // One program is installed, and nothing from the real system.
    s_directory = std::getenv("XDG_RUNTIME_DIR");
    fs::create_directories(s_directory / "data/applications");
    std::ofstream(s_directory / "data/applications/test.desktop")
        << "[Desktop Entry]\nType=Application\nName=Test\nCategories=Utility;\nExec=touch " << (s_directory / "launched").string() << '\n';
    fs::create_directories(s_directory / "Desktop");
    std::ofstream(s_directory / "Desktop/launcher.desktop")
        << "[Desktop Entry]\nType=Application\nName=Launcher\nExec=touch " << (s_directory / "desktop-launched").string() << '\n';
    fs::permissions(s_directory / "Desktop/launcher.desktop", fs::perms::owner_exec, fs::perm_options::add);
    ::setenv("HOME", s_directory.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (s_directory / "data").c_str(), 1);
    ::setenv("XDG_DATA_DIRS", "/nonexistent", 1);
    ::setenv("SERENE_NESTED", "1", 1); // leaves the message bus alone

    s_session = ::fork();
    if (s_session == 0) {
        ::execl(argv[1], argv[1], "--components", nullptr);
        ::_exit(127);
    }
    int const result = RunAll();
    ::kill(s_session, SIGTERM);
    int status = 0;
    ::waitpid(s_session, &status, 0);
    return result || !WIFEXITED(status) || WEXITSTATUS(status) != 0;
}
