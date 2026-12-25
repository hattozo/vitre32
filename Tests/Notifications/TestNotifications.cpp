// SPDX-License-Identifier: BSD-2-Clause
//   TestNotifications path/to/Notifications
// Runs as a session with a message bus of its own.
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <array>
#include <csignal>
#include <cstdio>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Vitre::Test;

namespace {

constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Window = 0xffffe1;
// The narrowest is 174 pixels wide, and the lowest ends above its tail.
constexpr int Left = 1280 - 3 - 174;
constexpr int Inside = Left + 100;
constexpr int Lowest = 719 - 20;

std::string Run(std::string const& command)
{
    std::string output;
    auto* pipe = ::popen(command.c_str(), "r");
    std::array<char, 256> buffer;
    while (std::fgets(buffer.data(), buffer.size(), pipe))
        output += buffer.data();
    ::pclose(pipe);
    return output;
}

int Notify(std::string const& title, std::string const& body, std::string const& actions = "", int timeout = 0, int replaces = 0, std::string const& hints = "{}")
{
    auto const output = Run("gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications "
                            "--method org.freedesktop.Notifications.Notify Test "
        + std::to_string(replaces) + " '' '" + title + "' '" + body + "' '[" + actions + "]' \"" + hints + "\" " + std::to_string(timeout));
    int id = 0;
    std::sscanf(output.c_str(), "(uint32 %d,)", &id);
    return id;
}

// How high the first notification is, measured beside its text
int Bottom(Client& client)
{
    auto const image = client.Screenshot();
    int height = 32;
    while (height < 600 && image->At(1280 - 7, 719 - height) == Window)
        ++height;
    return height;
}

constexpr char const* LongText = "You probably want to install the binutils, gcc, and make ports from the root of the Serenity repository. This text goes on for a while, "
                                  "as only the first four lines are shown until someone points to it. Some programs write whole letters here, although nobody wants to read that much in "
                                  "a small balloon, and so it has to end somewhere. Here is the end of the fifth line, and then there is one more.";

}

TEST(AppearsAndIsReplaced)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 100);
    int const id = Notify("make Not Available", LongText);
    CHECK(id > 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Window; }));
    CHECK(client.Screenshot()->At(1280 - 3 - 330, Lowest - 8) == Desktop);
    CHECK(Notify("Other", "text", "", 0, id) == id);
    int const second = Notify("Second", "text");
    CHECK(second != id);
    // Once the first one is as small as its new text
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return image->At(Left + 3, Lowest - 70) == Window && image->At(Left + 3, Lowest - 55) == Desktop; }));
    // The close button.
    client.MovePointer(1280 - 3 - 12, Lowest - 54 + 12);
    client.Click(1280 - 3 - 12, Lowest - 54 + 12, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 70) != Window; }));
    Run("gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications "
        "--method org.freedesktop.Notifications.CloseNotification " + std::to_string(second));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Desktop; }));
}

TEST(GrowsWhileHovered)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 100);
    int const id = Notify("make Not Available", LongText, "", 1500);
    CHECK(id > 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Window; }));
    int const small = Bottom(client);
    auto const before = client.Screenshot();
    CHECK(small < 125);
    client.MovePointer(Inside, 680);
    // Not at once, but in steps.
    std::vector<int> heights;
    CHECK(client.WaitFor([&] {
        heights.push_back(Bottom(client));
        return heights.back() >= small + 10;
    }));
    // It stays for as long as someone reads it.
    ::usleep(1800000);
    CHECK(Bottom(client) >= small + 10);
    client.MovePointer(100, 100);
    CHECK(client.WaitFor([&] { return Bottom(client) == small; }));
    // Nothing is left of the larger one's shadow.
    CHECK(client.WaitFor([&] {
        auto const after = client.Screenshot();
        for (int y = 520; y < 720; ++y) {
            for (int x = 1280 - 350; x < 1280; ++x) {
                if (after->At(x, y) != before->At(x, y))
                    return false;
            }
        }
        return true;
    }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Desktop; })); // expired
}

TEST(CriticalOnesShowEverything)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 100);
    int const id = Notify("Low Battery", LongText);
    CHECK(id > 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Window; }));
    int const small = Bottom(client);
    CHECK(Notify("Low Battery", LongText, "", 2500, id, "{'urgency': <byte 2>}") == id);
    CHECK(client.WaitFor([&] { return Bottom(client) >= small + 10; }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Desktop; }));
}

TEST(LetsTheMouseThroughBesideIt)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Behind", 0x00aa00, 1270, 600);
    CHECK(Notify("One", "text", "", 1200) > 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Window; }));
    client.clicks = 0;
    client.Click(Inside, 200, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.clicks == 1; }));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) != Window; }));
}

// The tail is 16 pixels from the nearest edge of the balloon.
TEST(PointsToTheIcon)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 100);
    auto const isTailAt = [](Buffer const& image, int x) { return image.At(x, 718) != Desktop && image.At(x - 3, 718) == Desktop && image.At(x + 3, 718) == Desktop; };
    int id = Notify("Left", "text", "", 0, 0, "{'x-vitre32-anchor': <400>}");
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isTailAt(*image, 880) && image->At(880 - 14, Lowest - 20) == Window && image->At(880 - 18, Lowest - 20) == Desktop; }));
    // There is no room to the right.
    CHECK(Notify("Right", "text", "", 0, id, "{'x-vitre32-anchor': <60>}") == id);
    CHECK(client.WaitFor([&] { auto const image = client.Screenshot(); return isTailAt(*image, 1220) && image->At(1220 + 14, Lowest - 20) == Window && image->At(1220 + 18, Lowest - 20) == Desktop; }));
    Run("gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications --method org.freedesktop.Notifications.CloseNotification " + std::to_string(id));
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(1220, Lowest - 20) == Desktop; }));
}

TEST(TellsWhatWasClicked)
{
    Client client;
    client.StartInput();
    client.MovePointer(100, 100);
    auto* monitor = ::popen("exec timeout 4 gdbus monitor --session --dest org.freedesktop.Notifications", "r");
    ::usleep(500000);
    CHECK(Notify("Question", "Really?", "\"default\", \"\", \"yes\", \"Yes\"") > 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 70) == Window; })); // taller, for the button
    client.Click(Inside, Lowest - 12 + 2 - 11, BTN_LEFT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(Left + 3, Lowest - 8) == Desktop; }));
    std::string output;
    std::array<char, 256> buffer;
    while (std::fgets(buffer.data(), buffer.size(), monitor))
        output += buffer.data();
    ::pclose(monitor);
    CHECK(output.find("ActionInvoked") != std::string::npos && output.find("'yes'") != std::string::npos);
    CHECK(output.find("NotificationClosed") != std::string::npos);
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    if (std::system("command -v gdbus >/dev/null") != 0)
        return 77;
    pid_t const pid = ::fork();
    if (pid == 0) {
        ::execl(argv[1], argv[1], nullptr);
        ::_exit(127);
    }
    for (int i = 0; i < 100 && Run("gdbus call --session --dest org.freedesktop.DBus --object-path / --method org.freedesktop.DBus.NameHasOwner org.freedesktop.Notifications").find("true") == std::string::npos; ++i)
        ::usleep(50000);
    int const result = RunAll();
    ::kill(pid, SIGTERM);
    ::waitpid(pid, nullptr, 0);
    return result;
}
