// SPDX-License-Identifier: BSD-2-Clause
//   TestDesktop path/to/Desktop
// Moves an icon to another place, where it stays.
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <LibVitreCore/ConfigFile.h>

#include <csignal>
#include <filesystem>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

constexpr std::uint32_t Background = 0x3a6ea5;
char const* s_desktop;

// Cells of 75x75, with the icon at the top
bool HasIcon(Buffer const& image, int column, int row)
{
    for (int y = 4; y < 34; ++y) {
        for (int x = 22; x < 54; ++x) {
            if (image.At(column * 75 + x, row * 75 + y) != Background)
                return true;
        }
    }
    return false;
}

struct Program {
    pid_t pid { ::fork() };
    Program()
    {
        if (pid == 0) {
            ::execl(s_desktop, s_desktop, nullptr);
            ::_exit(127);
        }
    }
    ~Program()
    {
        ::kill(pid, SIGTERM);
        ::waitpid(pid, nullptr, 0);
    }
};

}

TEST(IconsStayWhereTheyWereMoved)
{
    Client client;
    client.StartInput();
    client.MovePointer(700, 500);
    {
        Program const desktop;
        CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return HasIcon(*image, 0, 0) && HasIcon(*image, 0, 1) && HasIcon(*image, 0, 2); }));
        // The second one, My Computer
        client.MovePointer(37, 75 + 18);
        client.Button(BTN_LEFT, true);
        for (int i = 0; i < 10; ++i) {
            client.MovePointerBy(30, 15);
            client.Sync();
            ::usleep(i == 0 ? 200000 : 20000);
        }
        client.Button(BTN_LEFT, false);
        CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return HasIcon(*image, 4, 3) && !HasIcon(*image, 0, 1) && HasIcon(*image, 0, 2); }));
    }
    auto const file = ConfigFile::Load(std::filesystem::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32/Desktop.ini");
    CHECK(file && file->GetInt("Places", "Column2") == 4 && file->GetInt("Places", "Row2") == 3);
    CHECK(client.WaitFor([&] { return !HasIcon(*client.Screenshot(), 0, 0); }));
    Program const again;
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return HasIcon(*image, 4, 3) && HasIcon(*image, 0, 0) && !HasIcon(*image, 0, 1); }));
}

// My Computer and its like are no files, but disappear and come back all the same.
TEST(UsualIconsCanBeRemoved)
{
    Client client;
    client.StartInput();
    auto const config = std::filesystem::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32";
    std::filesystem::remove(config / "Desktop.ini");
    client.MovePointer(700, 500);
    Program const desktop;
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return HasIcon(*image, 0, 0) && HasIcon(*image, 0, 1) && HasIcon(*image, 0, 2); }));
    client.Click(37, 150 + 18, BTN_LEFT);
    client.Shortcut({ KEY_DELETE });
    ::usleep(700000);
    client.Shortcut({ KEY_Y });
    ::usleep(300000);
    client.Shortcut({ KEY_ENTER });
    CHECK(client.WaitFor([&] { return !HasIcon(*client.Screenshot(), 0, 2); }));
    auto settings = ConfigFile::Load(config / "Settings.ini");
    CHECK(settings && settings->GetBool("DesktopIcons", "Trash") == false);
    if (!settings)
        return;
    settings->Set("DesktopIcons", "Trash", "true");
    settings->Set("DesktopIcons", "Computer", "false");
    settings->Set("DesktopIcons", "Documents", "false");
    CHECK(settings->Save(config / "Settings.ini"));
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return HasIcon(*image, 0, 0) && !HasIcon(*image, 0, 1); }));
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    s_desktop = argv[1];
    // Nothing of the user's
    auto const home = std::filesystem::path(std::getenv("XDG_RUNTIME_DIR")) / "home";
    std::filesystem::create_directories(home);
    ::setenv("HOME", home.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (home / "data").c_str(), 1);
    return RunAll();
}
