// SPDX-License-Identifier: BSD-2-Clause
// Shows the login screen, checks passwords and starts sessions, as root. It is small on
// purpose, and knows neither Qt nor files that others can write.
//
//   LogonManager [--login-screen PROGRAM] [--user NAME]
//
// The login screen (vitre32-login) runs as a user of its own without any rights and speaks
// with it as Message.h says. Passwords are PAM's matter (vitre32-logon in /etc/pam.d), and
// each session has a process of its own for that, see Worker.h.
//
// --test DIRECTORY is for the tests, and refuses to run as root: there, everybody has the
// rights of whoever runs it, and the services of PAM are in that directory.
#include "Manager.h"
#include "Worker.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string_view>
#include <unistd.h>

int main(int argc, char** argv)
{
    using namespace Vitre::Logon;
    Options options { "/proc/self/exe", VITRE_LOGIN_SCREEN, "vitre32-login" };
    bool isWorker = false;
    for (int i = 1; i < argc; ++i) {
        std::string_view const option = argv[i];
        auto const value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (option == "--worker") {
            isWorker = true;
        } else if (option == "--login-screen") {
            options.loginScreen = value();
        } else if (option == "--user") {
            options.user = value();
        } else if (option == "--test") {
            options.test = value();
            options.directory = options.test + "/run";
        } else {
            std::fputs("usage: LogonManager [--login-screen PROGRAM] [--user NAME]\n", stderr);
            return 2;
        }
    }
    if (options.test.empty() ? ::geteuid() != 0 : ::geteuid() == 0 || ::getuid() != ::geteuid()) {
        std::fputs(options.test.empty() ? "LogonManager: only root can do this\n" : "LogonManager: not as root\n", stderr);
        return 2;
    }
    if (isWorker) {
        // The session must not have it.
        if (::fcntl(3, F_SETFD, FD_CLOEXEC) != 0)
            return 2;
        return RunWorker(3, options.test);
    }
    return Manager(options).Run();
}
