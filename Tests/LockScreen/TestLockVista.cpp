// SPDX-License-Identifier: BSD-2-Clause
// The lock screen of Windows Vista on two screens:
//   TestLockVista path/to/LockScreen
// The password is checked by a script, as in TestLockScreen.
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Vitre;
using namespace Vitre::Test;
namespace fs = std::filesystem;

static constexpr std::uint32_t Green = 0x00aa00;

static bool IsBlack(Client& client)
{
    auto const image = client.Screenshot();
    for (int y = 0; y < image->height; y += 3) {
        for (int x = 0; x < image->width; ++x) {
            if (image->At(x, y) != 0)
                return false;
        }
    }
    return true;
}

TEST(ShowsOnlyOneAndFadesOnlyBack)
{
    ::setenv("VITRE_TEST_OUTPUT", "0", 1);
    Client first;
    ::setenv("VITRE_TEST_OUTPUT", "1", 1);
    Client second;
    first.StartInput();
    TestWindow window(first, "Secret", Green, 700, 400);
    // The program may still be starting. Until the lock is there, the window has its
    // full color: nothing turns dark.
    bool sawFade = false;
    auto const color = [&] { return first.Screenshot()->At(640, 300); };
    CHECK(first.WaitFor([&] { return color() == Green; }));
    CHECK(first.WaitFor([&] {
        first.Shortcut({ KEY_LEFTMETA, KEY_L });
        for (int i = 0; i < 30; ++i) {
            auto const now = color();
            if (now != Green)
                return true;
            ::usleep(3000);
        }
        return false;
    }));
    for (int i = 0; i < 20; ++i) {
        auto const now = color();
        sawFade = sawFade || ((now & 0xff00ff) == 0 && (now & 0xff00) != 0);
        ::usleep(3000);
    }
    CHECK(!sawFade);
    // The main one asks, and the other stays black.
    CHECK(first.WaitFor([&] { return IsBlack(first) != IsBlack(second); }));
    ::usleep(200000);
    CHECK(IsBlack(first) != IsBlack(second));

    // The keyboard stays there wherever the pointer is.
    for (int const way : { 3000, -3000 }) {
        first.MovePointerBy(way, 0);
        first.Sync();
    }
    first.MovePointerBy(IsBlack(second) ? 3000 : -3000, 0);
    for (auto const key : { KEY_R, KEY_I, KEY_G, KEY_H, KEY_T, KEY_ENTER })
        first.Shortcut({ std::uint32_t(key) });
    CHECK(first.WaitFor([&] {
        auto const now = color();
        sawFade = sawFade || ((now & 0xff00ff) == 0 && (now & 0xff00) != 0 && now != Green);
        return now == Green;
    }));
    CHECK(sawFade);
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    fs::path const directory = std::getenv("XDG_RUNTIME_DIR");
    std::ofstream(directory / "Check") << "#!/bin/sh\n[ \"$1\" = --test ] && exit\nread -r password\n[ \"$password\" = right ]\n";
    fs::permissions(directory / "Check", fs::perms::owner_all);
    ::setenv("HOME", directory.c_str(), 1);
    ::setenv("VITRE_NESTED", "1", 1);
    ConfigFile settings;
    settings.Set("Shell", "Edition", "Vista");
    settings.Save(XdgPaths::SettingsFile());
    ::usleep(1200000); // the compositor looks once a second
    pid_t const lockScreen = ::fork();
    if (lockScreen == 0) {
        ::execl(argv[1], argv[1], "--check", (directory / "Check").c_str(), nullptr);
        ::_exit(127);
    }
    int const result = RunAll();
    ::kill(lockScreen, SIGTERM);
    ::waitpid(lockScreen, nullptr, 0);
    return result;
}
