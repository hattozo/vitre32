// SPDX-License-Identifier: BSD-2-Clause
// Locks and unlocks a session:
//   TestLockScreen path/to/LockScreen
// The password is checked by a script. Never test with a real account: several
// wrong passwords can lock it.
#define VITRE32_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Vitre32::Test;
namespace fs = std::filesystem;

namespace {

constexpr std::uint32_t Desktop = 0x505050;
constexpr std::uint32_t Green = 0x00aa00;
constexpr std::uint32_t Blue = 0x0000ff;
fs::path s_directory;
char const* s_program;
pid_t s_lockScreen { -1 };

void StartLockScreen()
{
    s_lockScreen = ::fork();
    if (s_lockScreen == 0) {
        auto const checker = (s_directory / "Check").string();
        ::execl(s_program, s_program, "--check", checker.c_str(), nullptr);
        ::_exit(127);
    }
}

void StopLockScreen(int signal)
{
    ::kill(s_lockScreen, signal);
    ::waitpid(s_lockScreen, nullptr, 0);
}

int Count(Client& client, std::uint32_t color)
{
    auto const image = client.Screenshot();
    int count = 0;
    for (int y = 0; y < 720; ++y) {
        for (int x = 0; x < 1280; ++x)
            count += image->At(x, y) == color;
    }
    return count;
}

// The window that asks for the password is in the middle.
bool AsksForPassword(Client& client)
{
    auto const image = client.Screenshot();
    return image->At(480, 400) == 0xd4d0c8 && image->At(300, 100) == Desktop;
}

// Everything that was sent has been acted on when the program can answer.
int Attempts()
{
    std::ifstream file(s_directory / "attempts");
    int count = 0;
    for (std::string line; std::getline(file, line);)
        ++count;
    return count;
}

void Type(Client& client, std::vector<std::uint32_t> const& keys)
{
    for (auto key : keys)
        client.Shortcut({ key });
}
std::vector<std::uint32_t> const Right { KEY_R, KEY_I, KEY_G, KEY_H, KEY_T, KEY_ENTER };
std::vector<std::uint32_t> const Wrong { KEY_W, KEY_R, KEY_O, KEY_N, KEY_G, KEY_ENTER };

// LockScreen may still be starting.
bool Lock(Client& client)
{
    return client.WaitFor([&] {
        if (AsksForPassword(client))
            return true;
        client.Shortcut({ KEY_LEFTMETA, KEY_L });
        ::usleep(100000);
        return false;
    });
}

bool Unlock(Client& client, TestWindow const& window)
{
    // The field may still be busy with an earlier attempt.
    return client.WaitFor([&] {
        // The window may be on another screen.
        if (!AsksForPassword(client) && client.keyboardSurface == window.surface)
            return true;
        Type(client, Right);
        ::usleep(100000);
        return false;
    });
}

}

TEST(RefusesWithoutWayToUnlock)
{
    Client client;
    client.StartInput();
    std::ofstream(s_directory / "broken") << "";
    TestWindow window(client, "Visible", Green, 1000, 500);
    int const visible = Count(client, Green);
    CHECK(client.WaitFor([&] {
        client.Shortcut({ KEY_LEFTMETA, KEY_L });
        ::usleep(100000);
        return Count(client, Green) < visible; // the message about it
    }));
    CHECK(client.Screenshot()->At(200, 200) == Green);
    CHECK(client.WaitFor([&] {
        Type(client, { KEY_ENTER });
        return Count(client, Green) == visible;
    }));
    fs::remove(s_directory / "broken");
}

TEST(HidesTheSessionUntilUnlocked)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Secret", Green, 700, 400);
    client.WaitFor([&] { return client.keyboardSurface == window.surface; });
    int const visible = Count(client, Green);
    CHECK(visible > 0);
    CHECK(Lock(client));
    CHECK(Count(client, Green) == 0);
    client.Sync();
    CHECK(client.keyboardSurface == nullptr);

    // Neither input nor shortcuts get through, and new windows stay hidden.
    client.keys.clear();
    client.clicks = 0;
    int const menus = client.menuRequests;
    {
        TestWindow late(client, "Late", Blue, 700, 400);
        client.Click(320, 200, BTN_LEFT);
        client.Click(320, 200, BTN_RIGHT);
        client.Click(640, 360, BTN_LEFT);
        Type(client, { KEY_LEFTMETA, KEY_A, KEY_BACKSPACE });
        client.Shortcut({ KEY_LEFTALT, KEY_TAB });
        client.Shortcut({ KEY_LEFTALT, KEY_F4 });
        client.Shortcut({ KEY_LEFTMETA, KEY_D });
        client.Sync();
        CHECK(Count(client, Blue) == 0);
        CHECK(!late.closed);
    }
    CHECK(client.keys.empty());
    CHECK(client.clicks == 0);
    CHECK(client.menuRequests == menus);
    CHECK(!window.closed);
    CHECK(AsksForPassword(client));

    Type(client, { KEY_BACKSPACE, KEY_BACKSPACE, KEY_BACKSPACE });
    int const before = Attempts();
    Type(client, Wrong);
    CHECK(client.WaitFor([&] { return Attempts() == before + 1; }));
    ::usleep(300000);
    CHECK(AsksForPassword(client));
    CHECK(Count(client, Green) == 0);

    CHECK(Unlock(client, window));
    CHECK(client.WaitFor([&] { return Count(client, Green) == visible; }));
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
    client.keys.clear();
    Type(client, { KEY_A });
    CHECK(client.WaitFor([&] { return client.keys == std::vector<std::uint32_t> { KEY_A }; }));
}

TEST(EndsMenusAndDrags)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Menu", Green, 700, 400);
    client.Click(640, 160 - 12, BTN_RIGHT); // the titlebar, more or less
    client.MovePointer(500, 150);
    client.Button(BTN_LEFT, true);
    CHECK(Lock(client));
    client.MovePointer(900, 500);
    client.Button(BTN_LEFT, false);
    CHECK(Unlock(client, window));
    CHECK(!window.closed);
}

TEST(StaysLockedWhenTheProgramDies)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Secret", Green, 700, 400);
    CHECK(Lock(client));
    StopLockScreen(SIGKILL);
    CHECK(client.WaitFor([&] { return Count(client, 0x000000) == 1280 * 720; }));
    client.keys.clear();
    Type(client, { KEY_A });
    client.Sync();
    CHECK(client.keys.empty());

    StartLockScreen(); // takes over without being asked
    CHECK(client.WaitFor([&] { return AsksForPassword(client); }));
    CHECK(Count(client, Green) == 0);
    CHECK(Unlock(client, window));
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    s_program = argv[1];
    s_directory = std::getenv("XDG_RUNTIME_DIR");
    std::ofstream(s_directory / "Check") << R"(#!/bin/sh
if [ "$1" = --test ]; then
    [ ! -e "$XDG_RUNTIME_DIR/broken" ]
    exit
fi
read -r password
echo attempt >> "$XDG_RUNTIME_DIR/attempts"
[ "$password" = right ]
)";
    fs::permissions(s_directory / "Check", fs::perms::owner_all);
    ::setenv("HOME", s_directory.c_str(), 1);
    ::setenv("VITRE32_NESTED", "1", 1); // leaves the computer's own events alone
    StartLockScreen();
    int const result = RunAll();
    StopLockScreen(SIGTERM);
    return result;
}
