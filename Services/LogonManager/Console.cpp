// SPDX-License-Identifier: BSD-2-Clause
#include "Console.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace Vitre::Logon::Console {

static int Open(int console)
{
    int const fd = ::open(("/dev/tty" + std::to_string(console)).c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0)
        std::fprintf(stderr, "LogonManager: console %d: %s\n", console, std::strerror(errno));
    return fd;
}

int Active()
{
    int const fd = Open(0);
    if (fd < 0)
        return 0;
    vt_stat state {};
    bool const ok = ::ioctl(fd, VT_GETSTATE, &state) == 0;
    ::close(fd);
    return ok ? state.v_active : 0;
}

bool Activate(int console)
{
    int const fd = Open(console);
    if (fd < 0)
        return false;
    bool ok = ::ioctl(fd, VT_ACTIVATE, console) == 0;
    // A program that hangs could keep its console in front forever.
    for (int tries = 0; ok && tries < 100 && Active() != console; ++tries)
        ::usleep(20000);
    ok = ok && Active() == console;
    ::close(fd);
    return ok;
}

int FindFree()
{
    int const fd = Open(0);
    if (fd < 0)
        return 0;
    vt_stat state {};
    int found = 0;
    if (::ioctl(fd, VT_GETSTATE, &state) == 0) {
        for (int console = 8; console <= 15 && !found; ++console) {
            if (!(state.v_state & (1 << console)))
                found = console;
        }
    }
    ::close(fd);
    return found;
}

void ShowText(int console)
{
    int const fd = Open(console);
    if (fd < 0)
        return;
    vt_mode mode {};
    mode.mode = VT_AUTO;
    ::ioctl(fd, VT_SETMODE, &mode);
    ::ioctl(fd, KDSKBMODE, K_UNICODE);
    ::ioctl(fd, KDSETMODE, KD_TEXT);
    ::close(fd);
}

void Release(int console)
{
    ShowText(console);
    if (int const fd = Open(0); fd >= 0) {
        ::ioctl(fd, VT_DISALLOCATE, console);
        ::close(fd);
    }
}

bool Enter(int console)
{
    int const fd = Open(console);
    if (fd < 0)
        return false;
    // 1: also if somebody else has it
    if (::ioctl(fd, TIOCSCTTY, 1) != 0)
        std::perror("LogonManager: TIOCSCTTY");
    bool ok = true;
    for (int target = 0; target <= 2; ++target)
        ok = ::dup2(fd, target) >= 0 && ok;
    ::close(fd);
    return ok;
}

}
