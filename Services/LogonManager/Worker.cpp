// SPDX-License-Identifier: BSD-2-Clause
// A worker hears:
//   open KIND SERVICE USER CONSOLE LOCK    KIND is "greeter", who has no password, or "user"
//   answer TEXT
//   start COUNT ARGUMENT... NAME=VALUE...
//   stop
// and says what the login screen hears, and also:
//   opened UID
// It ends together with the session. The file LOCK is locked for as long as that lasts, so
// that a LogonManager that was started again knows of it.
#include "Worker.h"
#include "Console.h"

#include <LibVitreCore/LogonMessage.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <vector>

namespace Vitre::Logon {

static constexpr int s_patience = 7000; // milliseconds that a session has to end

static std::optional<int> NumberOf(std::string const& text)
{
    int number = 0;
    auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc {} || end != text.data() + text.size())
        return std::nullopt;
    return number;
}

// Passes the questions of PAM on and waits for the answers.
static int Converse(int count, pam_message const** messages, pam_response** result, void* data)
{
    // Once the session has begun, nobody is there who could answer.
    int const socket = *static_cast<int*>(data);
    if (socket < 0)
        return PAM_CONV_ERR;
    if (count <= 0 || count > PAM_MAX_NUM_MSG)
        return PAM_CONV_ERR;
    auto* answers = static_cast<pam_response*>(std::calloc(std::size_t(count), sizeof(pam_response)));
    if (!answers)
        return PAM_BUF_ERR;
    auto const giveUp = [&] {
        for (int i = 0; i < count; ++i) {
            if (answers[i].resp) {
                ::explicit_bzero(answers[i].resp, std::strlen(answers[i].resp));
                std::free(answers[i].resp);
            }
        }
        std::free(answers);
        return PAM_CONV_ERR;
    };
    for (int i = 0; i < count; ++i) {
        std::string const text = messages[i]->msg ? messages[i]->msg : "";
        switch (messages[i]->msg_style) {
        case PAM_ERROR_MSG:
        case PAM_TEXT_INFO:
            if (!Send(socket, { "tell", text }))
                return giveUp();
            break;
        case PAM_PROMPT_ECHO_OFF:
        case PAM_PROMPT_ECHO_ON: {
            if (!Send(socket, { "ask", messages[i]->msg_style == PAM_PROMPT_ECHO_ON ? "visible" : "secret", text }))
                return giveUp();
            auto answer = Receive(socket);
            if (!answer || answer->size() != 2 || answer->front() != "answer" || answer->back().size() >= PAM_MAX_RESP_SIZE)
                return giveUp();
            answers[i].resp = ::strdup(answer->back().c_str());
            Wipe(answer->back());
            if (!answers[i].resp)
                return giveUp();
            break;
        }
        default:
            return giveUp();
        }
    }
    *result = answers;
    return PAM_SUCCESS;
}

// What was wrong with the name or the password, which the login screen says in its own words
static bool IsRefusal(int status)
{
    return status == PAM_AUTH_ERR || status == PAM_USER_UNKNOWN || status == PAM_MAXTRIES || status == PAM_PERM_DENIED || status == PAM_CRED_INSUFFICIENT;
}

// Becomes the user and the program. Only returns if something is wrong.
static void Become(passwd const& user, int console, char** environment, Message const& arguments, bool isTest)
{
    sigset_t none;
    ::sigemptyset(&none);
    ::sigprocmask(SIG_SETMASK, &none, nullptr);
    for (int signal = 1; signal < NSIG; ++signal)
        ::signal(signal, SIG_DFL);
    ::setsid();
    if (!isTest) {
        // logind changes its owner as well, but only for as long as it is in front.
        if (console > 0 && !Console::Enter(console))
            return;
        if (::setgid(user.pw_gid) != 0 || ::setuid(user.pw_uid) != 0) {
            std::perror("LogonManager: setuid");
            return;
        }
        // It must not be possible to go back.
        if (user.pw_uid != 0 && (::setuid(0) == 0 || ::seteuid(0) == 0))
            return;
    }
    ::umask(022);
    if (::chdir(user.pw_dir) != 0 && ::chdir("/") != 0)
        return;
    // Many systems set $PATH and more there.
    static constexpr char s_script[] = "[ ! -f /etc/profile ] || . /etc/profile; [ ! -f \"$HOME/.profile\" ] || . \"$HOME/.profile\"; exec \"$@\"";
    std::vector<char const*> command { "/bin/sh", "-c", s_script, "vitre32-session" };
    if (isTest)
        command[2] = "exec \"$@\"";
    for (auto const& argument : arguments)
        command.push_back(argument.c_str());
    command.push_back(nullptr);
    ::execve(command[0], const_cast<char**>(command.data()), environment);
    std::perror("LogonManager: /bin/sh");
}

namespace {

class Worker {
public:
    Worker(int socket, std::string const& test)
        : m_socket(socket)
        , m_test(test)
    {
    }
    ~Worker()
    {
        if (m_pam)
            ::pam_end(m_pam, m_status);
    }

    int Run();

private:
    bool Begin();
    bool Authenticate();
    bool Open(Message const& start);
    int Wait();
    bool Fail(char const* what)
    {
        std::fprintf(stderr, "LogonManager: %s: %s\n", what, ::pam_strerror(m_pam, m_status));
        if (IsRefusal(m_status))
            Send(m_socket, { "refused" });
        else
            Send(m_socket, { "failed", ::pam_strerror(m_pam, m_status) });
        return false;
    }
    bool Fail(std::string const& why)
    {
        std::fprintf(stderr, "LogonManager: %s\n", why.c_str());
        Send(m_socket, { "failed", why });
        return false;
    }
    bool SetVariable(std::string const& variable)
    {
        m_status = ::pam_putenv(m_pam, variable.c_str());
        return m_status == PAM_SUCCESS;
    }

    int m_socket;
    int m_questions { m_socket }; // where those of PAM go
    std::string const& m_test;
    bool m_isGreeter { false };
    bool m_isAutomatic { false }; // LogonManager has decided that no password is needed
    std::string m_service;
    std::string m_name;
    std::string m_lock;
    int m_console { 0 };
    pam_handle_t* m_pam { nullptr };
    int m_status { PAM_SUCCESS };
    pid_t m_child { -1 };
};

}

bool Worker::Begin()
{
    auto const order = Receive(m_socket);
    if (!order || order->size() != 6 || order->front() != "open")
        return false;
    m_isGreeter = (*order)[1] == "greeter";
    m_isAutomatic = (*order)[1] == "automatic";
    m_service = (*order)[2];
    m_name = (*order)[3];
    m_console = NumberOf((*order)[4]).value_or(0);
    m_lock = (*order)[5];

    pam_conv const conversation { Converse, &m_questions };
    if (m_test.empty())
        m_status = ::pam_start(m_service.c_str(), m_name.c_str(), &conversation, &m_pam);
    else
        m_status = ::pam_start_confdir(m_service.c_str(), m_name.c_str(), &conversation, (m_test + "/pam.d").c_str(), &m_pam);
    if (m_status != PAM_SUCCESS) {
        m_pam = nullptr;
        return Fail(std::string("PAM could not be started"));
    }
    auto const terminal = "tty" + std::to_string(m_console);
    m_status = ::pam_set_item(m_pam, PAM_TTY, terminal.c_str());
    return m_status == PAM_SUCCESS || Fail("PAM_TTY");
}

bool Worker::Authenticate()
{
    if (!m_isAutomatic) {
        m_status = ::pam_authenticate(m_pam, 0);
        if (m_status != PAM_SUCCESS)
            return Fail("the password");
    }
    m_status = ::pam_acct_mgmt(m_pam, 0);
    if (m_status == PAM_NEW_AUTHTOK_REQD)
        m_status = ::pam_chauthtok(m_pam, PAM_CHANGE_EXPIRED_AUTHTOK);
    return m_status == PAM_SUCCESS || Fail("the account");
}

bool Worker::Open(Message const& start)
{
    // start COUNT ARGUMENT... NAME=VALUE...
    auto const count = start.size() >= 3 && start.front() == "start" ? NumberOf(start[1]).value_or(0) : 0;
    if (count < 1 || std::size_t(count) + 2 > start.size())
        return Fail(std::string("nothing to start"));
    Message const arguments(start.begin() + 2, start.begin() + 2 + count);

    // A module may have changed the name.
    void const* name = nullptr;
    if (::pam_get_item(m_pam, PAM_USER, &name) == PAM_SUCCESS && name)
        m_name = static_cast<char const*>(name);
    auto const* found = m_test.empty() ? ::getpwnam(m_name.c_str()) : ::getpwuid(::getuid());
    if (!found)
        return Fail(std::string("this user does not exist"));
    // The next call of any module may overwrite it.
    std::string const login = found->pw_name;
    std::string home = found->pw_dir && *found->pw_dir ? found->pw_dir : "/";
    std::string const shell = found->pw_shell && *found->pw_shell ? found->pw_shell : "/bin/sh";
    passwd user {};
    user.pw_uid = found->pw_uid;
    user.pw_gid = found->pw_gid;
    user.pw_dir = home.data();
    if (m_isGreeter && m_test.empty() && user.pw_uid == 0)
        return Fail(std::string("the login screen must not run as root"));

    int const lock = ::open(m_lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (lock < 0 || ::flock(lock, LOCK_EX | LOCK_NB) != 0)
        return Fail(std::string("there already is a session on this console"));
    auto const owner = std::string(m_isGreeter ? "greeter " : "user ") + std::to_string(user.pw_uid) + " " + std::to_string(::getpid()) + "\n";
    if (::ftruncate(lock, 0) != 0 || ::write(lock, owner.data(), owner.size()) < 0)
        std::perror("LogonManager: the lock");

    if (m_test.empty() && ::initgroups(login.c_str(), user.pw_gid) != 0)
        return Fail(std::string("the groups of this user are not known"));
    m_status = ::pam_setcred(m_pam, PAM_ESTABLISH_CRED);
    // Many systems refuse this if no password was checked before. sshd goes on, too, if
    // somebody logs on with a key.
    if (m_status != PAM_SUCCESS && !m_isAutomatic)
        return Fail("the credentials");
    // pam_systemd reads the first ones.
    Message variables { "XDG_SEAT=seat0", "XDG_VTNR=" + std::to_string(m_console), std::string("XDG_SESSION_CLASS=") + (m_isGreeter ? "greeter" : "user"),
        "HOME=" + home, "USER=" + login, "LOGNAME=" + login, "SHELL=" + shell, "PATH=/usr/local/sbin:/usr/local/bin:/usr/bin:/bin", "TERM=linux" };
    variables.insert(variables.end(), start.begin() + 2 + count, start.end());
    for (auto const& variable : variables) {
        if (!SetVariable(variable))
            return Fail("the environment");
    }
    m_status = ::pam_open_session(m_pam, 0);
    if (m_status != PAM_SUCCESS) {
        Fail("the session");
        ::pam_setcred(m_pam, PAM_DELETE_CRED);
        return false;
    }
    char** environment = ::pam_getenvlist(m_pam);
    m_child = environment ? ::fork() : -1;
    if (m_child == 0) {
        Become(user, m_console, environment, arguments, !m_test.empty());
        ::_exit(127);
    }
    for (auto** variable = environment; variable && *variable; ++variable)
        std::free(*variable);
    std::free(environment);
    if (m_child < 0) {
        ::pam_close_session(m_pam, 0);
        ::pam_setcred(m_pam, PAM_DELETE_CRED);
        return Fail(std::string("no process could be started"));
    }
    Send(m_socket, { "opened", std::to_string(user.pw_uid) });
    return true; // the lock stays until this process ends
}

int Worker::Wait()
{
    sigset_t signals;
    ::sigemptyset(&signals);
    for (int const signal : { SIGCHLD, SIGTERM, SIGINT, SIGHUP })
        ::sigaddset(&signals, signal);
    ::sigprocmask(SIG_BLOCK, &signals, nullptr);
    int const events = ::signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
    int stopped = 0; // how often it was told to end
    int status = 0;
    auto const stop = [&] { ::kill(-m_child, stopped++ == 0 ? SIGTERM : SIGKILL); };
    while (true) {
        pid_t ended = 0;
        while ((ended = ::waitpid(-1, &status, WNOHANG)) > 0 && ended != m_child) { }
        if (ended == m_child || (ended < 0 && errno == ECHILD))
            break;
        pollfd sources[] { { events, POLLIN, 0 }, { m_socket, POLLIN, 0 } };
        if (::poll(sources, 2, stopped ? s_patience : -1) == 0) {
            stop();
            continue;
        }
        if (sources[0].revents) {
            signalfd_siginfo info {};
            while (::read(events, &info, sizeof info) == sizeof info) {
                if (info.ssi_signo == SIGTERM && !stopped)
                    stop();
            }
        }
        if (sources[1].revents) {
            // Without LogonManager the session goes on.
            if (auto const message = Receive(m_socket); !message)
                m_socket = -1;
            else if (!message->empty() && message->front() == "stop" && !stopped)
                stop();
        }
    }
    ::close(events);
    m_status = ::pam_close_session(m_pam, 0);
    ::pam_setcred(m_pam, PAM_DELETE_CRED);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int Worker::Run()
{
    if (!Begin() || (!m_isGreeter && !Authenticate()))
        return 1;
    if (!m_isGreeter && !Send(m_socket, { "ready" }))
        return 1;
    // The login screen has to go first, which can take as long as it wants.
    auto const start = Receive(m_socket);
    m_questions = -1;
    if (!start || !Open(*start))
        return 1;
    return Wait();
}

int RunWorker(int socket, std::string const& test)
{
    // Whoever can read its memory could read the password.
    ::prctl(PR_SET_DUMPABLE, 0);
    // Wait() asks for them.
    sigset_t signals;
    ::sigemptyset(&signals);
    ::sigaddset(&signals, SIGCHLD);
    ::sigaddset(&signals, SIGHUP);
    ::sigprocmask(SIG_BLOCK, &signals, nullptr);
    ::signal(SIGPIPE, SIG_IGN);
    return Worker(socket, test).Run();
}

}
