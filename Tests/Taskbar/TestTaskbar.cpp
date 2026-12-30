// SPDX-License-Identifier: BSD-2-Clause
// Runs the real desktop session, and uses it as a person would:
//   TestTaskbar path/to/SessionManager path/to/TrayProgram
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include "WindowServer/TestClient.h"

#include <unistd.h>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <linux/input-event-codes.h>
#include <sys/wait.h>

using namespace Vitre::Test;
namespace fs = std::filesystem;

namespace {

constexpr int PanelTop = 720 - 28;
constexpr std::uint32_t Desktop = 0x3a6ea5;
constexpr std::uint32_t Panel = 0xd4d0c8;
constexpr std::uint32_t Green = 0x00aa00;
fs::path s_directory;
pid_t s_session { -1 };
char const* s_trayProgram;

pid_t StartProgram(std::vector<char const*> arguments)
{
    arguments.push_back(nullptr);
    pid_t const pid = ::fork();
    if (pid == 0) {
        ::execvp(arguments[0], const_cast<char**>(arguments.data()));
        ::_exit(127);
    }
    return pid;
}

bool WaitForPixel(Client& client, int x, int y, std::uint32_t color)
{
    return client.WaitFor([&] { return client.Screenshot()->At(x, y) == color; });
}

int CountColor(auto const& image, std::uint32_t color)
{
    int count = 0;
    for (int y = 0; y < PanelTop; ++y) {
        for (int x = 0; x < 1280; ++x)
            count += image.At(x, y) == color;
    }
    return count;
}

// The start button is as wide as its text. What follows is right beside it.
int StartEnd(Client& client)
{
    auto const image = client.Screenshot();
    int x = 20;
    while (x < 200 && image->At(x, 700) != 0x404040)
        ++x;
    return x;
}

// The left edge of the start menu, just above the panel.
bool MenuIsOpen(Client& client) { return client.Screenshot()->At(3, PanelTop - 5) == 0xffffff; }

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
    // My Documents, My Computer and the Recycle Bin come first, so the
    // launcher is in the fourth cell.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        for (int y = 228; y < 258; ++y) {
            for (int x = 24; x < 56; ++x) {
                if (image->At(x, y) != Desktop)
                    return true;
            }
        }
        return false;
    }));
    client.time += 1000;
    client.MovePointer(37, 243);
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
    // Programs, and its only folder, which holds the only program.
    for (auto key : { KEY_P, KEY_RIGHT, KEY_ENTER }) {
        client.Shortcut({ std::uint32_t(key) });
        ::usleep(150000);
    }
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "launched"); }));
    CHECK(client.WaitFor([&] { return !MenuIsOpen(client); }));
}

TEST(RunCommands)
{
    Client client;
    client.StartInput();
    auto const type = [&](std::string const& text) {
        static constexpr std::uint32_t letters[] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
            KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z };
        for (char const c : text)
            client.Shortcut({ letters[c - 'a'] });
        client.Shortcut({ KEY_ENTER });
    };
    // It is right above the start button, and has no button in the taskbar.
    auto const isOpen = [&] {
        auto const image = client.Screenshot();
        return image->At(100, PanelTop - 10) == Panel && image->At(100, PanelTop - 2) == Desktop && image->At(2, PanelTop - 10) == Desktop;
    };
    auto const hasError = [&] { return client.Screenshot()->At(640, 360) != Desktop; };
    client.Shortcut({ KEY_LEFTMETA, KEY_R });
    CHECK(client.WaitFor(isOpen));
    CHECK(client.WaitFor([&] { return client.foreign.empty(); }));
    ::usleep(200000);
    type("vitretestcommand"); // see main()
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "ran"); }));
    CHECK(client.WaitFor([&] { return !isOpen(); }));
    ::usleep(1300000);
    CHECK(!hasError() && !isOpen());

    client.Shortcut({ KEY_LEFTMETA, KEY_R });
    CHECK(client.WaitFor(isOpen));
    ::usleep(200000);
    type("asdfqwer");
    CHECK(client.WaitFor([&] { return hasError() && !isOpen(); }));
    ::usleep(200000);
    client.Shortcut({ KEY_ENTER });
    CHECK(client.WaitFor([&] { return !hasError() && isOpen(); }));
    ::usleep(200000);
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return !isOpen(); }));
}

TEST(WindowButtonMinimizesAndRestores)
{
    Client client;
    client.StartInput();
    // Icons may have the color of titlebars too.
    int const usual = CountColor(*client.Screenshot(), 0x0a246a);
    TestWindow window(client, "A Window", Green);
    CHECK(WaitForPixel(client, 640, 400, Green));
    // After the quick launch bar. The active window's button is pushed in: its corner is dark.
    int left = 0;
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        for (left = StartEnd(client) + 2; left < 120; ++left) {
            if (image->At(left, 700) == 0x404040 && image->At(left + 1, 700) == 0x808080)
                return true;
        }
        return false;
    }));
    int const active = CountColor(*client.Screenshot(), 0x0a246a);
    client.Click(left + 40, 706, BTN_LEFT);
    // Its titlebar flies to the button, and the window waits for that.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return CountColor(*image, Green) > 0 && CountColor(*image, 0x0a246a) > active + 5;
    }));
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), 0x0a246a) == usual; }));
    CHECK(WaitForPixel(client, 640, 400, Desktop));
    CHECK(WaitForPixel(client, left, 700, 0xffffff));
    client.Click(left + 40, 706, BTN_LEFT);
    CHECK(WaitForPixel(client, 640, 400, Green));
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
}

TEST(ShowDesktopButton)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "A Window", Green);
    CHECK(WaitForPixel(client, 640, 400, Green));
    // In the quick launch bar, where nothing else is. Flat until the pointer
    // is over it.
    int const button = StartEnd(client) + 24;
    auto const isRaised = [&] {
        auto const image = client.Screenshot();
        for (int x = button - 13; x < button - 8; ++x) {
            if (image->At(x, 706) == 0xffffff)
                return true;
        }
        return false;
    };
    CHECK(!isRaised());
    client.Click(button, 706, BTN_LEFT);
    CHECK(WaitForPixel(client, 640, 400, Desktop));
    CHECK(client.WaitFor(isRaised));
    client.Click(button, 706, BTN_LEFT);
    CHECK(WaitForPixel(client, 640, 400, Green));
}

TEST(VolumeKeysAndPopup)
{
    auto const volumeIs = [](std::string const& expected) {
        std::string line;
        std::getline(std::ifstream(s_directory / "volume") >> std::ws, line);
        return line.starts_with(expected);
    };
    Client client;
    client.StartInput();
    CHECK(client.WaitFor([&] { return volumeIs("0.40"); }));
    // Both the taskbar and the program that sets the volume need a moment.
    CHECK(client.WaitFor([&] {
        client.Shortcut({ KEY_VOLUMEUP });
        ::usleep(100000);
        return !volumeIs("0.40");
    }));
    client.Shortcut({ KEY_MUTE });
    CHECK(client.WaitFor([&] { std::ifstream file(s_directory / "volume"); std::string text; std::getline(file, text); return text.ends_with("[MUTED]"); }));
    client.Shortcut({ KEY_MUTE });
    CHECK(client.WaitFor([&] { std::ifstream file(s_directory / "volume"); std::string text; std::getline(file, text); return !text.empty() && !text.ends_with("[MUTED]"); }));
    // It goes on while the key is held, and turns the sound on again.
    client.Shortcut({ KEY_MUTE });
    auto const volume = [] {
        std::ifstream file(s_directory / "volume");
        double value = 0;
        std::string muted;
        file >> value >> muted;
        return std::pair(value, muted.empty());
    };
    CHECK(client.WaitFor([&] { return !volume().second; }));
    auto const before = volume().first;
    client.Key(KEY_VOLUMEUP, true);
    client.Sync();
    CHECK(client.WaitFor([&] { return volume().second && volume().first > before + 0.15; }));
    client.Key(KEY_VOLUMEUP, false);
    client.Sync();
    ::usleep(500000);
    auto const after = volume().first;
    ::usleep(300000);
    CHECK(volume().first == after);
}

TEST(MicrophoneKey)
{
    auto const isOff = [] {
        std::ifstream file(s_directory / "microphone");
        std::string text;
        std::getline(file, text);
        return text.ends_with("[MUTED]");
    };
    Client client;
    client.StartInput();
    // F20 is what older ThinkPads send for it.
    client.Shortcut({ KEY_F20 });
    CHECK(client.WaitFor(isOff));
    client.Shortcut({ KEY_F20 });
    CHECK(client.WaitFor([&] { return !isOff(); }));
}

TEST(TrayIcon)
{
    Client client;
    client.StartInput();
    auto const directory = s_directory.string();
    pid_t const program = StartProgram({ s_trayProgram, directory.c_str() });
    int x = 0;
    auto const find = [&] {
        auto const image = client.Screenshot();
        for (x = 1279; x > 640; --x) {
            if (image->At(x, 706) == 0x00ff00)
                return true;
        }
        return false;
    };
    CHECK(client.WaitFor(find));
    x -= 6;
    client.Click(x, 706, BTN_LEFT);
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "tray-clicked"); }));
    // Its menu comes from the other program, and opens above the panel.
    client.Click(x, 706, BTN_RIGHT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(x - 20, PanelTop - 10) != Desktop; }));
    // The taskbar's own menu, which is much higher, stays closed.
    ::usleep(300000);
    CHECK(client.Screenshot()->At(x - 20, PanelTop - 100) == Desktop);
    client.Shortcut({ KEY_DOWN });
    client.Shortcut({ KEY_ENTER });
    CHECK(client.WaitFor([] { return fs::exists(s_directory / "tray-chosen"); }));
    ::kill(program, SIGKILL);
    ::waitpid(program, nullptr, 0);
    CHECK(client.WaitFor([&] { return !find(); }));
}

// A program without an icon gets one as long as its notification is there.
TEST(LendsAnIcon)
{
    Client client;
    auto const call = [](std::string const& what) {
        std::string output;
        auto* pipe = ::popen(("gdbus call --session --dest org.vitre32.Taskbar --object-path /Tray --method org.vitre32.Tray." + what).c_str(), "r");
        for (int c = std::fgetc(pipe); c != EOF; c = std::fgetc(pipe))
            output += char(c);
        ::pclose(pipe);
        return output;
    };
    auto const before = client.Screenshot();
    CHECK(call("ShowFor 6 Nobody Nobody 0") == "(-1,)\n");
    int place = 0;
    CHECK(std::sscanf(call("LendIcon 7 Nobody '@ay []'").c_str(), "(%d,)", &place) == 1 && place > 8 && place < 640);
    auto const isThere = [&] {
        auto const image = client.Screenshot();
        int different = 0;
        for (int x = 1280 - place - 8; x < 1280 - place + 8; ++x) {
            for (int y = 698; y < 714; ++y)
                different += image->At(x, y) != before->At(x, y);
        }
        return different > 20;
    };
    CHECK(client.WaitFor(isThere));
    CHECK(call("LendIcon 8 Nobody '@ay []'") == "(" + std::to_string(place) + ",)\n"); // the same one
    call("TakeBack 7");
    ::usleep(200000);
    CHECK(isThere());
    call("TakeBack 8");
    CHECK(client.WaitFor([&] { return !isThere(); }));
}

// Browsers ask for that by name on the message bus, and not for the program for folders.
TEST(ShowsFilesForBrowsers)
{
    Client client;
    client.StartInput();
    auto const folder = s_directory / "Some files";
    fs::create_directories(folder);
    std::ofstream(folder / "one.txt") << "1";
    auto const call = "gdbus call --session --dest org.freedesktop.FileManager1 --object-path /org/freedesktop/FileManager1 "
                      "--method org.freedesktop.FileManager1.ShowItems \"['file://" + s_directory.string() + "/Some%20files/one.txt', '--empty-trash']\" '' >/dev/null";
    CHECK(client.Screenshot()->At(640, 300) == Desktop);
    CHECK(std::system(call.c_str()) == 0);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 300) != Desktop; }));
    ::usleep(300000);
    client.Shortcut({ KEY_LEFTALT, KEY_F4 });
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(640, 300) == Desktop; }));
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

TEST(ButtonsCanBeRearranged)
{
    Client client;
    client.StartInput();
    TestWindow first(client, "AAAA", Green, 200, 200);
    TestWindow second(client, "MMMMMMMM", Green, 200, 200);
    // Clicking a button activates its window, which tells them apart. The
    // others may have disappeared a moment ago.
    auto const focusedBy = [&](int x) {
        client.Click(x, 706, BTN_LEFT);
        client.WaitFor([&] { return client.keyboardSurface == first.surface || client.keyboardSurface == second.surface; });
        ::usleep(150000);
        client.Sync();
        return client.keyboardSurface;
    };
    // After the quick launch bar
    int const one = 160;
    int const two = one + 163;
    CHECK(client.WaitFor([&] { return client.Window("MMMMMMMM") != nullptr; }));
    // The taskbar draws them a little after it learns of the windows.
    auto const hasButton = [&](int x) {
        auto const image = client.Screenshot();
        for (int y = 698; y < 714; ++y) {
            for (int i = x - 30; i < x + 10; ++i) {
                if (image->At(i, y) == 0) // its text
                    return true;
            }
        }
        return false;
    };
    CHECK(client.WaitFor([&] { return hasButton(one) && hasButton(two); }));
    CHECK(focusedBy(one) == first.surface);
    CHECK(focusedBy(two) == second.surface);
    client.Drag(one, 706, two + 60, 706, BTN_LEFT);
    ::usleep(150000);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == second.surface; })); // dragging is no click
    CHECK(focusedBy(two) == first.surface);
    CHECK(focusedBy(one) == second.surface);
    client.Drag(two, 706, one - 30, 706, BTN_LEFT);
    ::usleep(150000);
    CHECK(focusedBy(one) == first.surface);
}

TEST(QuickLaunchCanBeChanged)
{
    Client client;
    client.StartInput();
    int const icon = StartEnd(client) + 24;
    auto const settings = fs::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32/Settings.ini";
    auto const read = [&] {
        std::ifstream file(settings);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    fs::create_directories(settings.parent_path());
    // Without the button that is there by default.
    std::ofstream(settings) << "[Taskbar]\nQuickLaunch=\n";
    CHECK(WaitForPixel(client, icon, 706, Panel));
    std::ofstream(settings) << "[Taskbar]\nQuickLaunch=test.desktop\n";
    // Its icon appears without a restart.
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        for (int x = icon - 8; x < icon + 8; ++x) {
            if (image->At(x, 706) != Panel)
                return true;
        }
        return false;
    }));
    ::usleep(400000); // it may be replaced once more, as the file was written in two steps
    client.Click(icon, 706, BTN_RIGHT);
    ::usleep(400000);
    client.Shortcut({ KEY_DOWN });
    client.Shortcut({ KEY_ENTER });
    CHECK(client.WaitFor([&] { return read().find("QuickLaunch=\n") != std::string::npos; }));
    CHECK(WaitForPixel(client, icon, 706, Panel));
    fs::remove(settings);
}

TEST(QuickLaunchCanBeRearranged)
{
    Client client;
    client.StartInput();
    int const first = StartEnd(client) + 24;
    int const second = first + 24;
    auto const settings = fs::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32/Settings.ini";
    auto const read = [&] {
        std::ifstream file(settings);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    auto const applications = s_directory / "data/applications";
    std::ofstream(applications / "second.desktop") << "[Desktop Entry]\nType=Application\nName=Second\nExec=true\nIcon=help-browser\n";
    // One that is not installed keeps its place.
    std::ofstream(settings) << "[Taskbar]\nQuickLaunch=test.desktop,missing.desktop,second.desktop\n";
    auto const hasIcon = [&](int x) {
        auto const image = client.Screenshot();
        for (int i = x - 7; i < x + 7; ++i) {
            if (image->At(i, 706) != Panel)
                return true;
        }
        return false;
    };
    CHECK(client.WaitFor([&] { return hasIcon(first) && hasIcon(second); }));
    ::usleep(1500000); // as the usual ones may still be there, which look the same, or come once more
    client.Drag(first, 706, second + 8, 706, BTN_LEFT);
    CHECK(client.WaitFor([&] { return read().find("QuickLaunch=second.desktop,missing.desktop,test.desktop\n") != std::string::npos; }));
    ::usleep(1500000); // the file is written before the icons have moved
    client.Drag(second, 706, first - 10, 706, BTN_LEFT);
    CHECK(client.WaitFor([&] { return read().find("QuickLaunch=test.desktop,missing.desktop,second.desktop\n") != std::string::npos; }));
    fs::remove(applications / "second.desktop");
    fs::remove(settings);
}

TEST(HidesByItself)
{
    Client client;
    client.StartInput();
    client.MovePointer(640, 300);
    auto const settings = fs::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32/Settings.ini";
    std::ofstream(settings) << "[Taskbar]\nAutoHide=true\n";
    CHECK(WaitForPixel(client, 500, 700, Desktop));
    CHECK(client.Screenshot()->At(500, 719) != Desktop); // enough for the pointer
    client.MovePointer(500, 719);
    CHECK(WaitForPixel(client, 500, 700, Panel));
    client.MovePointer(500, 300);
    CHECK(WaitForPixel(client, 500, 700, Desktop));
    // The start menu brings it back.
    client.Shortcut({ KEY_LEFTMETA });
    CHECK(client.WaitFor([&] { return MenuIsOpen(client); }));
    CHECK(WaitForPixel(client, 500, 700, Panel));
    client.Shortcut({ KEY_ESC });
    CHECK(WaitForPixel(client, 500, 700, Desktop));
    fs::remove(settings);
    CHECK(WaitForPixel(client, 500, 700, Panel));
}

// Windows 2000 has no lock, so the taskbar can always be dragged to another edge.
TEST(MovesToAnotherEdge)
{
    Client client;
    client.StartInput();
    CHECK(WaitForPixel(client, 500, 700, Panel));
    auto const drag = [&](int x, int y, int toX, int toY) {
        client.MovePointer(x, y);
        client.Button(BTN_LEFT, true);
        for (int i = 1; i <= 8; ++i) {
            client.MovePointerBy((toX - x) / 8, (toY - y) / 8);
            client.Sync();
            ::usleep(20000);
        }
        client.Button(BTN_LEFT, false);
        client.Sync();
    };
    drag(800, 706, 8, 346);
    CHECK(WaitForPixel(client, 20, 400, Panel) && WaitForPixel(client, 500, 700, Desktop));
    client.Click(20, 12, BTN_LEFT); // the Start button
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(70, 5) != Desktop; }));
    client.Shortcut({ KEY_ESC });
    drag(20, 400, 1260, 408);
    CHECK(WaitForPixel(client, 1260, 400, Panel) && WaitForPixel(client, 20, 400, Desktop));
    drag(1260, 400, 660, 8);
    CHECK(WaitForPixel(client, 800, 12, Panel) && WaitForPixel(client, 1260, 400, Desktop));
    drag(800, 12, 800, 708);
    CHECK(WaitForPixel(client, 500, 700, Panel) && WaitForPixel(client, 800, 12, Desktop));
}

TEST(ArrangesWindows)
{
    Client client;
    client.StartInput();
    TestWindow first(client, "First", 0xaa0000, 200, 200);
    TestWindow second(client, "Second", Green, 200, 200);
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) > 0; }));
    // The menu of the taskbar: Tile Windows Vertically.
    auto const choose = [&](std::uint32_t key) {
        client.Click(900, 706, BTN_RIGHT);
        ::usleep(400000);
        client.Shortcut({ key });
    };
    choose(KEY_E);
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return image->At(320, 100) == Green && image->At(320, 650) == Green && image->At(960, 100) == 0xaa0000 && image->At(960, 650) == 0xaa0000;
    }));
    choose(KEY_H);
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return image->At(100, 100) == Green && image->At(1200, 100) == Green && image->At(100, 600) == 0xaa0000 && image->At(1200, 600) == 0xaa0000;
    }));
    // The active one is in front of the others.
    choose(KEY_S);
    CHECK(client.WaitFor([&] {
        auto const image = client.Screenshot();
        return image->At(500, 300) == Green && image->At(10, 300) == 0xaa0000 && image->At(1200, 300) == Desktop;
    }));
}

TEST(ScreenshotOfARegion)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Subject", Green, 600, 300);
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) > 0; }));
    client.MovePointer(20, 400);
    client.Shortcut({ KEY_LEFTSHIFT, KEY_SYSRQ });
    // Everything becomes paler until a region is marked.
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 0; }));
    CHECK(client.Screenshot()->At(500, PanelTop + 10) != Panel);
    client.Drag(600, 300, 700, 380, BTN_LEFT);
    // The window that shows it has a picture of the green part.
    CHECK(client.WaitFor([&] { return client.Window("Screenshot") != nullptr; }));
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) > 101 * 81 / 2; }));
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return client.Window("Screenshot") == nullptr; }));

    // To the clipboard, without a window.
    client.Shortcut({ KEY_LEFTMETA, KEY_LEFTSHIFT, KEY_S });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 0; }));
    client.Drag(600, 300, 700, 380, BTN_LEFT);
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 600 * 300; }));
    CHECK(client.Window("Screenshot") == nullptr);

    // Escape cancels.
    client.Shortcut({ KEY_LEFTSHIFT, KEY_SYSRQ });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 0; }));
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 600 * 300; }));
}

TEST(BatteryInTheTray)
{
    Client client;
    client.StartInput();
    // There is one from the start, before the loudspeaker and the clock.
    CHECK(client.Window("Power Meter") == nullptr);
    int x = 1278;
    auto const image = client.Screenshot();
    while (x > 900 && image->At(x, 706) != 0x808080)
        --x; // the left end of the tray's frame
    client.MovePointer(x + 14, 706);
    for (bool const down : { true, false, true, false })
        client.Button(BTN_LEFT, down);
    CHECK(client.WaitFor([&] { return client.Window("Power Meter") != nullptr; }));
    zwlr_foreign_toplevel_handle_v1_close(client.Window("Power Meter")->handle);
    CHECK(client.WaitFor([&] { return client.Window("Power Meter") == nullptr; }));
}

TEST(TaskManagerIsThereWhenNeeded)
{
    Client client;
    client.StartInput();
    auto const count = [&] {
        client.Sync();
        return std::count_if(client.foreign.begin(), client.foreign.end(), [](auto const& window) { return !window->closed && window->title == "Windows Task Manager"; });
    };
    auto const press = [&] { client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_ESC }); };
    auto const id = [] {
        int number = 0;
        for (auto const& entry : fs::directory_iterator(s_directory / "Vitre32")) {
            if (entry.path().extension() == ".pid" && entry.path().filename().string().starts_with("SystemMonitor"))
                std::ifstream(entry.path()) >> number;
        }
        return number;
    };
    press();
    CHECK(client.WaitFor([&] { return count() == 1; }));
    TestWindow window(client, "Other", Green);
    CHECK(client.WaitFor([&] { return client.keyboardSurface == window.surface; }));
    // The same one comes to the front.
    int const first = id();
    CHECK(first > 1);
    press();
    CHECK(client.WaitFor([&] { return client.keyboardSurface != window.surface; }));
    ::usleep(500000);
    CHECK(count() == 1 && id() == first);
    // It comes back after a crash,
    ::kill(first, SIGSEGV);
    CHECK(client.WaitFor([&] { return id() != first && count() == 1; }));
    // and is replaced if it hangs.
    int const second = id();
    ::kill(second, SIGSTOP);
    press();
    CHECK(client.WaitFor([&] { return id() != second && count() == 1; }));
    ::usleep(500000);
    CHECK(count() == 1);
    // Unless the user ends it.
    zwlr_foreign_toplevel_handle_v1_close(client.Window("Windows Task Manager")->handle);
    CHECK(client.WaitFor([&] { return count() == 0; }));
    ::usleep(500000);
    CHECK(count() == 0);
}

// Also in front of a program in full screen that hangs.
TEST(TaskManagerStaysOnTop)
{
    Client client;
    client.StartInput();
    auto const path = (fs::path(s_trayProgram).parent_path() / "SystemMonitor").string();
    auto const start = [&] {
        auto const program = StartProgram({ path.c_str() });
        CHECK(client.WaitFor([&] { return client.Window("Windows Task Manager") != nullptr; }));
        ::usleep(500000);
        return program;
    };
    auto const isInFront = [&] { return client.Screenshot()->At(640, 360) != Green; };
    pid_t program = start();
    {
        TestWindow game(client, "Game", Green, 1000, 600);
        xdg_toplevel_set_fullscreen(game.toplevel, nullptr);
        CHECK(client.WaitFor([&] { return client.keyboardSurface == game.surface && client.Screenshot()->At(20, 710) == Green; }));
        CHECK(isInFront());
        ::kill(program, SIGTERM);
        ::waitpid(program, nullptr, 0);
        CHECK(client.WaitFor([&] { return !isInFront(); }));
        // Unless the user turned that off
        auto const settings = fs::path(std::getenv("XDG_CONFIG_HOME")) / "Vitre32/Settings.ini";
        std::ofstream(settings, std::ios::app) << "\n[SystemMonitor]\nAlwaysOnTop=false\n";
        program = start();
        CHECK(isInFront()); // as it is the active one
        zwlr_foreign_toplevel_handle_v1_activate(client.Window("Game")->handle, client.seat);
        CHECK(client.WaitFor([&] { return !isInFront(); }));
    }
    ::kill(program, SIGTERM);
    ::waitpid(program, nullptr, 0);
    CHECK(client.WaitFor([&] { return client.Window("Windows Task Manager") == nullptr; }));
}

TEST(DesktopMenuIsAboveWindows)
{
    Client client;
    client.StartInput();
    TestWindow window(client, "Covers", Green, 600, 300);
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 600 * 300; }));
    auto const image = client.Screenshot();
    int left = 0;
    while (left < 1280 && image->At(left, 300) != Green)
        ++left;
    client.Click(left - 30, 300, BTN_RIGHT);
    CHECK(client.WaitFor([&] { return client.Screenshot()->At(left + 3, 320) != Green; }));
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Green) == 600 * 300; }));
}

TEST(SecurityWindow)
{
    Client client;
    client.StartInput();
    CHECK(WaitForPixel(client, 500, 700, Panel));
    client.Shortcut({ KEY_LEFTCTRL, KEY_LEFTALT, KEY_DELETE });
    // It covers the taskbar, and has a window in the upper third.
    CHECK(WaitForPixel(client, 500, 700, Desktop));
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Panel) > 30000; }));
    // Another one on top, from which Escape leads back.
    ::usleep(500000);
    auto const before = CountColor(*client.Screenshot(), Panel);
    client.Shortcut({ KEY_LEFTALT, KEY_L });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Panel) != before; }));
    ::usleep(500000);
    client.Shortcut({ KEY_ESC });
    CHECK(client.WaitFor([&] { return CountColor(*client.Screenshot(), Panel) == before; }));
    CHECK(client.Screenshot()->At(500, 700) == Desktop);
    client.Shortcut({ KEY_ESC });
    CHECK(WaitForPixel(client, 500, 700, Panel));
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
    if (argc != 3)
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
    ::setenv("VITRE_NESTED", "1", 1); // leaves the message bus alone

    // Stands in for the sound system, whose volume must not change.
    fs::create_directories(s_directory / "bin");
    std::ofstream(s_directory / "bin/wpctl") << R"(#!/bin/sh
state=$XDG_RUNTIME_DIR/volume
[ "$2" != @DEFAULT_AUDIO_SOURCE@ ] || state=$XDG_RUNTIME_DIR/microphone
[ -e "$state" ] || echo "0.40 " > "$state"
read -r volume muted < "$state"
case $1 in
get-volume) echo "Volume: $volume $muted"; exit ;;
set-volume) volume=$(echo "$3" | awk '{ printf "%.2f", $1 / 100 }') ;;
set-mute) [ "$3" = 1 ] || { [ "$3" = toggle ] && [ -z "$muted" ]; } && muted="[MUTED]" || muted= ;;
esac
echo "$volume $muted" > "$state.new" && mv "$state.new" "$state"
)";
    std::ofstream(s_directory / "bin/pactl") << "#!/bin/sh\nexit 1\n";
    for (auto const* name : { "bin/wpctl", "bin/pactl" })
        fs::permissions(s_directory / name, fs::perms::owner_all);
    ::setenv("PATH", ((s_directory / "bin").string() + ":" + std::getenv("PATH")).c_str(), 1);

    fs::create_directories(s_directory / "supply/BAT0");
    for (auto const& [file, text] : { std::pair { "type", "Battery" }, { "status", "Discharging" }, { "capacity", "63" } })
        std::ofstream(s_directory / "supply/BAT0" / file) << text << '\n';
    ::setenv("VITRE_TEST_POWER_SUPPLY", (s_directory / "supply").c_str(), 1);

    // A message bus of our own: tray icons must not reach the user's desktop.
    auto const address = "unix:path=" + (s_directory / "bus").string();
    ::setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);
    pid_t const bus = StartProgram({ "dbus-daemon", "--session", "--nofork", "--nopidfile", ("--address=" + address).c_str() });
    for (int i = 0; i < 100 && !fs::exists(s_directory / "bus"); ++i)
        ::usleep(20000);

    // For RunCommands
    fs::create_directories(s_directory / "bin");
    std::ofstream(s_directory / "bin/vitretestcommand") << "#!/bin/sh\ntouch '" << (s_directory / "ran").string() << "'\n";
    fs::permissions(s_directory / "bin/vitretestcommand", fs::perms::owner_all);
    ::setenv("PATH", ((s_directory / "bin").string() + ":" + std::getenv("PATH")).c_str(), 1);

    s_trayProgram = argv[2];
    s_session = StartProgram({ argv[1], "--components" });
    int const result = RunAll();
    ::kill(bus, SIGTERM);
    ::waitpid(bus, nullptr, 0);
    ::kill(s_session, SIGTERM);
    int status = 0;
    ::waitpid(s_session, &status, 0);
    return result || !WIFEXITED(status) || WEXITSTATUS(status) != 0;
}
