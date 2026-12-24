// SPDX-License-Identifier: BSD-2-Clause
// Checks the password of the user that runs it:
//   CheckPassword < password     exits with 0 if it is right, 1 if it is wrong
//   CheckPassword --test         exits with 0 if passwords can be checked at all
// Anything else that goes wrong is 2.
//
// Linux-PAM lets everyone check their own password. Where PAM needs root for
// that, as on FreeBSD and NetBSD, this must be installed setuid root.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <security/pam_appl.h>
#include <string>
#include <unistd.h>

static std::string s_password;

static int Answer(int count, pam_message const** messages, pam_response** result, void*)
{
    auto* responses = static_cast<pam_response*>(std::calloc(std::size_t(count), sizeof(pam_response)));
    if (!responses)
        return PAM_BUF_ERR;
    for (int i = 0; i < count; ++i) {
        // Only the password can be given; other questions get no answer.
        if (messages[i]->msg_style == PAM_PROMPT_ECHO_OFF)
            responses[i].resp = ::strdup(s_password.c_str());
    }
    *result = responses;
    return PAM_SUCCESS;
}

// Vitre32's own service if the administrator made one. Without a file, PAM uses
// "other", which usually refuses everything.
static char const* Service()
{
    for (auto const* service : { "vitre32", "login" }) {
        for (auto const* directory : { "/etc/pam.d/", "/usr/lib/pam.d/", "/usr/local/etc/pam.d/" }) {
            if (::access((std::string(directory) + service).c_str(), R_OK) == 0)
                return service;
        }
    }
    return nullptr;
}

int main(int argc, char** argv)
{
    auto const* user = ::getpwuid(::getuid());
    auto const* service = Service();
    if (!user || !service) {
        std::fputs("CheckPassword: there is no PAM service named vitre32 or login\n", stderr);
        return 2;
    }
    pam_conv const conversation { Answer, nullptr };
    pam_handle_t* pam = nullptr;
    if (::pam_start(service, user->pw_name, &conversation, &pam) != PAM_SUCCESS)
        return 2;
    if (argc == 2 && std::strcmp(argv[1], "--test") == 0) {
        ::pam_end(pam, PAM_SUCCESS);
        return 0;
    }

    for (int c = std::getchar(); c != EOF && c != '\n' && s_password.size() < 4096; c = std::getchar())
        s_password.push_back(char(c));
    int status = ::pam_authenticate(pam, 0);
    // The password was right, but the account may have been disabled since.
    if (status == PAM_SUCCESS) {
        int const account = ::pam_acct_mgmt(pam, 0);
        // An expired password still unlocks a session that is already open.
        if (account != PAM_NEW_AUTHTOK_REQD)
            status = account;
    }
    if (status != PAM_SUCCESS)
        std::fprintf(stderr, "CheckPassword: %s\n", ::pam_strerror(pam, status));
    ::pam_end(pam, status);
    for (auto& c : s_password)
        *const_cast<char volatile*>(&c) = 0;
    if (status == PAM_SUCCESS)
        return 0;
    return status == PAM_AUTH_ERR || status == PAM_MAXTRIES || status == PAM_PERM_DENIED || status == PAM_USER_UNKNOWN ? 1 : 2;
}
