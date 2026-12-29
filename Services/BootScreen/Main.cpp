// SPDX-License-Identifier: BSD-2-Clause
// What is to be seen while the computer starts:
//   BootScreen FILE      shows the pictures from MakeBootScreen, as root
//   BootScreen --leave   ends that; the last picture stays until another program draws
//   BootScreen --text    ends that and shows the console
//
// It begins before the real disk is there, and outlasts the change to it. All that it needs
// is in memory or open by then. LogonManager tells it when the login screen comes. If nobody
// does so for too long, something is wrong, and the console says what.
#include "Outputs.h"

#include <Keys.h>

#include <LibVitreCore/BootControl.h>

#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/kd.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Vitre;
using Clock = std::chrono::steady_clock;

static constexpr auto s_longest = std::chrono::seconds(90);
static constexpr auto s_lookEach = std::chrono::milliseconds(200);

static volatile std::sig_atomic_t s_stop = 0;

static int Listen()
{
    int const socket = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, BootControl::Socket.data(), BootControl::Socket.size());
    if (socket < 0 || ::bind(socket, reinterpret_cast<sockaddr*>(&address), socklen_t(offsetof(sockaddr_un, sun_path) + BootControl::Socket.size())) != 0 || ::listen(socket, 4) != 0)
        return -1;
    return socket;
}

// Whether somebody has to type something, such as the password of an encrypted disk, for
// which systemd has files there
static bool IsAsked(int run)
{
    int const directory = ::openat(run, "systemd/ask-password", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0)
        return false;
    auto* files = ::fdopendir(directory);
    bool isAsked = false;
    while (files && !isAsked) {
        auto const* file = ::readdir(files);
        if (!file)
            break;
        isAsked = std::strncmp(file->d_name, "ask.", 4) == 0;
    }
    if (files)
        ::closedir(files);
    return isAsked;
}

// F8 opens System Recovery Options, but only as long as the initramfs is there.
static bool OpenRecovery()
{
    if (::access("/etc/initrd-release", F_OK) != 0 || ::access("/var/lib/Vitre32/RecoveryPictures", F_OK) != 0 || ::access("/run/systemd/system", F_OK) != 0)
        return false;
    if (::fork() == 0) {
        ::execl("/usr/bin/systemctl", "systemctl", "--no-block", "--job-mode=replace-irreversibly", "start", "emergency.target", nullptr);
        ::_exit(1);
    }
    return true;
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::strncmp(argv[1], "--", 2) == 0)
        return BootControl::Tell(argv[1] + 2) ? 0 : 1;
    if (argc != 2) {
        std::fputs("usage: BootScreen FILE | --leave | --text\n", stderr);
        return 2;
    }
    auto const pictures = Boot::Pictures::Read(argv[1]);
    if (!pictures) {
        std::fprintf(stderr, "BootScreen: %s cannot be read\n", argv[1]);
        return 1;
    }
    int const socket = Listen();
    if (socket < 0) {
        std::perror("BootScreen: another one is there");
        return 1;
    }
    // systemd leaves programs with such a name alone when it changes to the real disk.
    argv[0][0] = '@';
    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    ::sigaction(SIGTERM, &action, nullptr);
    ::sigaction(SIGINT, &action, nullptr);
    ::signal(SIGPIPE, SIG_IGN);
    ::signal(SIGHUP, SIG_IGN);

    // These move to the real disk, where only what is open already can be reached.
    int const devices = ::open("/dev", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int const run = ::open("/run", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (::chdir("/") != 0 || devices < 0)
        return 1;
    // Otherwise the messages of the kernel and of systemd are drawn above everything.
    int console = -1;
    auto const setMode = [&](int mode) {
        if (console < 0)
            console = ::openat(devices, "tty1", O_RDWR | O_NOCTTY | O_CLOEXEC);
        if (console >= 0)
            ::ioctl(console, KDSETMODE, mode);
    };

    Recovery::Keys keys;
    Boot::Outputs outputs(devices, *pictures, [&](int width, int height) { return std::make_unique<Boot::Scene>(*pictures, width, height); });
    setMode(KD_GRAPHICS);
    auto const begin = Clock::now();
    auto shown = begin; // since when there is something to be seen
    bool isShown = false;
    auto nextLook = begin;
    bool isAside = false;
    bool isLeaving = false;
    int client = -1;
    while (!s_stop && !isLeaving && Clock::now() - begin < s_longest) {
        if (Clock::now() >= nextLook) {
            if (bool const isAsked = IsAsked(run); isAsked != isAside) {
                isAside = isAsked;
                if (isAside) {
                    outputs.Release();
                    setMode(KD_TEXT);
                } else {
                    setMode(KD_GRAPHICS);
                    outputs.Resume();
                }
            }
            if (!isAside)
                outputs.Look();
            keys.Look();
            // At the start, the first card may come at any moment.
            nextLook = Clock::now() + (outputs.HasCard() ? s_lookEach : std::chrono::milliseconds(0));
            if (!isShown && outputs.HasScreen()) {
                isShown = true;
                shown = Clock::now();
            }
        }
        if (!isAside)
            outputs.Draw(int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - shown).count()));
        keys.Read();
        if (keys.WasPressed(KEY_F8) && OpenRecovery())
            ::signal(SIGCHLD, SIG_IGN);
        pollfd sources[] { { socket, POLLIN, 0 }, { client, POLLIN, 0 } };
        if (::poll(sources, 2, 16) <= 0)
            continue;
        if (sources[0].revents && client < 0) {
            client = ::accept4(socket, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
            ucred peer {};
            socklen_t size = sizeof peer;
            if (client >= 0 && (::getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 || peer.uid != 0)) {
                ::close(client);
                client = -1;
            }
        } else if (client >= 0 && sources[1].revents) {
            char command[16] {};
            auto const length = ::recv(client, command, sizeof command - 1, 0);
            if (length > 0 && std::strcmp(command, "leave") == 0) {
                isLeaving = true;
            } else if (length > 0 && std::strcmp(command, "text") == 0) {
                s_stop = 1;
            } else {
                ::close(client);
                client = -1;
            }
        }
    }
    if (isLeaving) {
        // The console stays as it is, or it would be seen for a moment. Whoever draws next
        // changes that when it is done.
        if (!isAside)
            outputs.DrawEnd();
        outputs.Release();
        ::send(client, "yes", 3, MSG_NOSIGNAL);
        for (auto const end = Clock::now() + std::chrono::seconds(30); !s_stop && Clock::now() < end; ::usleep(50000)) {
            if (outputs.IsReplaced())
                return 0;
        }
    }
    outputs.Close();
    setMode(KD_TEXT);
    if (client >= 0 && !isLeaving)
        ::send(client, "yes", 3, MSG_NOSIGNAL);
    return 0;
}
