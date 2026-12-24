// SPDX-License-Identifier: BSD-2-Clause
// The same as CheckPasswordPam.cpp, for OpenBSD's own authentication. It must
// be installed with the group "auth" and the setgid bit.
#include <bsd_auth.h>
#include <cstdio>
#include <cstring>
#include <login_cap.h>
#include <pwd.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

int main(int argc, char** argv)
{
    auto const* user = ::getpwuid(::getuid());
    if (!user)
        return 2;
    if (argc == 2 && std::strcmp(argv[1], "--test") == 0)
        return ::access("/usr/libexec/auth/login_passwd", X_OK) == 0 ? 0 : 2;
    static char password[4096];
    if (!std::fgets(password, sizeof(password), stdin))
        password[0] = 0;
    password[std::strcspn(password, "\n")] = 0;
    char name[256];
    ::strlcpy(name, user->pw_name, sizeof(name));
    bool const ok = ::auth_userokay(name, nullptr, nullptr, password) != 0;
    ::explicit_bzero(password, sizeof(password));
    return ok ? 0 : 1;
}
