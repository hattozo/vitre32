// SPDX-License-Identifier: BSD-2-Clause
// Keeps the picture on the screens while one session follows another. It runs
// as root for as long as the login screen of Vitre32 is in use:
//
//   KeepScreen START-CONSOLE
//
// Without it, the kernel shows the text console between two compositors, in
// the mode that the screens prefer. Some stay black for seconds after that. It
// has two reasons to: the last program closed the graphics card, so this one
// keeps it open; and the console went back to text, so it gets no screen while
// a login screen or a session is in front. The consoles 2 to 7 are for people,
// and have it as usual. So has that of the login screen, if none appears.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <linux/kd.h>
#include <poll.h>
#include <set>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

#include <xf86drm.h>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

volatile std::sig_atomic_t s_stop = 0;

// The driver of the consoles that draws on the graphics card, or the one that
// draws nowhere
fs::path Driver(char const* wanted)
{
    std::error_code ec;
    for (fs::directory_iterator it("/sys/class/vtconsole", ec), end; !ec && it != end; it.increment(ec)) {
        std::string name;
        std::ifstream file(it->path() / "name");
        std::getline(file, name);
        if (name.find(wanted) != std::string::npos)
            return it->path() / "bind";
    }
    return {};
}

int Read(fs::path const& file)
{
    int value = -1;
    std::ifstream(file) >> value;
    return value;
}

void Write(fs::path const& file, bool on)
{
    std::ofstream(file) << (on ? 1 : 0) << std::flush;
}

// Changes nothing if it is so already
void ShowConsole(bool show)
{
    auto const screen = Driver("frame buffer");
    if (screen.empty() || Read(screen) == int(show))
        return;
    Write(screen, show);
    // The kernel only gives them back like that if the other driver was there
    // from the start. Otherwise that one has to let them go.
    if (auto const nowhere = Driver("dummy"); show && Read(screen) == 0 && !nowhere.empty())
        Write(nowhere, false);
    if (Read(screen) != int(show))
        std::fprintf(stderr, "KeepScreen: cannot turn the console %s\n", show ? "on" : "off");
}

// Keeps the cards open, also those that appear later. Whoever opens one first
// is its master, which has to be the compositor.
void OpenCards()
{
    static std::set<fs::path> s_open;
    std::error_code ec;
    for (fs::directory_iterator it("/dev/dri", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->path().filename().string().starts_with("card") || s_open.contains(it->path()))
            continue;
        int const fd = ::open(it->path().c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (drmIsMaster(fd))
            drmDropMaster(fd);
        s_open.insert(it->path());
    }
}

bool IsText(int console)
{
    int const fd = ::open(("/dev/tty" + std::to_string(console)).c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0)
        return true;
    int mode = KD_TEXT;
    ::ioctl(fd, KDGETMODE, &mode);
    ::close(fd);
    return mode == KD_TEXT;
}

}

int main(int argc, char** argv)
{
    int const loginConsole = argc > 1 ? std::atoi(argv[1]) : 1;
    // systemd ends everything else before the computer turns off, but leaves
    // programs with such a name alone. The last picture stays until then.
    if (argc > 0 && argv[0][0])
        argv[0][0] = '@';
    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    ::sigaction(SIGTERM, &action, nullptr);
    ::sigaction(SIGINT, &action, nullptr);

    int const active = ::open("/sys/class/tty/tty0/active", O_RDONLY | O_CLOEXEC);
    if (active < 0) {
        std::perror("KeepScreen: tty0");
        return 1;
    }
    bool hasStarted = false; // the first compositor is there
    auto textSince = Clock::now();
    while (!s_stop) {
        char name[16] {};
        ::lseek(active, 0, SEEK_SET);
        if (::read(active, name, sizeof name - 1) < 0)
            break;
        int const console = std::strncmp(name, "tty", 3) == 0 ? std::atoi(name + 3) : 0;
        bool const isText = IsText(console);
        if (!isText)
            textSince = Clock::now();
        OpenCards();
        // LogonManager has given up, and a text console takes its place.
        bool const hasFailed = isText && ::access("/run/vitre32-logon/failed", F_OK) == 0;
        if (hasFailed) {
            ShowConsole(true);
        } else if (console >= 2 && console <= 7) {
            // A session that somebody started there looks after itself.
            ShowConsole(true);
        } else if (!isText) {
            hasStarted = true;
            ShowConsole(false);
        } else if (hasStarted && Clock::now() - textSince > std::chrono::seconds(console == loginConsole ? 20 : 60)) {
            ShowConsole(true); // something is wrong, and says so there
        }
        pollfd event { active, POLLPRI | POLLERR, 0 };
        ::poll(&event, 1, hasStarted ? 1000 : 100);
    }
    ShowConsole(true);
    return 0;
}
