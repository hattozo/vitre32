// SPDX-License-Identifier: BSD-2-Clause
#include "PortablePty.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include VITRE32_PTY_HEADER

extern char** environ;

namespace Vitre32 {

static std::string ResolveProgram(std::string const& name)
{
    if (name.find('/') != std::string::npos)
        return name;
    auto const* env = std::getenv("PATH");
    std::string_view rest = env ? env : "/usr/local/bin:/usr/bin:/bin";
    while (!rest.empty()) {
        auto const end = rest.find(':');
        std::string path(rest.substr(0, end));
        path += '/';
        path += name;
        struct stat st {};
        if (::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(path.c_str(), X_OK) == 0)
            return path;
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
    }
    return {};
}

static std::vector<char*> Pointers(std::vector<std::string>& strings)
{
    std::vector<char*> result;
    for (auto& s : strings)
        result.push_back(s.data());
    result.push_back(nullptr);
    return result;
}

std::unique_ptr<PortablePty> PortablePty::Spawn(Options const& options, std::string& error)
{
    if (options.arguments.empty()) {
        error = "no program given";
        return {};
    }
    auto const program = ResolveProgram(options.arguments[0]);
    if (program.empty()) {
        error = options.arguments[0] + ": command not found";
        return {};
    }

    // Everything that allocates happens before the fork. The caller may have
    // threads, and then the child may only use async-signal-safe functions.
    auto arguments = options.arguments;
    std::vector<std::string> environment;
    for (char** entry = environ; entry && *entry; ++entry) {
        std::string_view const s(*entry);
        if (!options.environment.contains(std::string(s.substr(0, s.find('=')))))
            environment.emplace_back(s);
    }
    for (auto const& [key, value] : options.environment)
        environment.push_back(key + '=' + value);
    auto const argv = Pointers(arguments);
    auto const envp = Pointers(environment);

    // The child reports a failed exec here. A successful one closes the pipe.
    int status[2];
    if (::pipe2(status, O_CLOEXEC) < 0) {
        error = std::strerror(errno);
        return {};
    }

    struct winsize size {};
    size.ws_col = options.columns;
    size.ws_row = options.rows;
    int fd = -1;
    pid_t const pid = ::forkpty(&fd, nullptr, nullptr, &size);
    if (pid < 0) {
        error = std::strerror(errno);
        ::close(status[0]);
        ::close(status[1]);
        return {};
    }

    if (pid == 0) {
        for (int sig : { SIGHUP, SIGINT, SIGQUIT, SIGPIPE, SIGALRM, SIGTERM, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU })
            ::signal(sig, SIG_DFL);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        if (options.workingDirectory.empty() || ::chdir(options.workingDirectory.c_str()) == 0)
            ::execve(program.c_str(), argv.data(), envp.data());
        int const code = errno;
        [[maybe_unused]] auto const n = ::write(status[1], &code, sizeof(code));
        ::_exit(127);
    }

    ::close(status[1]);
    int code = 0;
    ssize_t n;
    do {
        n = ::read(status[0], &code, sizeof(code));
    } while (n < 0 && errno == EINTR);
    ::close(status[0]);
    if (n == static_cast<ssize_t>(sizeof(code))) {
        error = options.arguments[0] + ": " + std::strerror(code);
        ::close(fd);
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) { }
        return {};
    }

    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    return std::unique_ptr<PortablePty>(new PortablePty(fd, pid));
}

PortablePty::~PortablePty()
{
    if (!TryWait())
        ::kill(m_pid, SIGHUP);
    ::close(m_fd);
    TryWait();
}

ssize_t PortablePty::Read(char* buffer, std::size_t size)
{
    ssize_t n;
    do {
        n = ::read(m_fd, buffer, size);
    } while (n < 0 && errno == EINTR);
    return n < 0 && errno == EIO ? 0 : n;
}

ssize_t PortablePty::Write(char const* data, std::size_t size)
{
    ssize_t n;
    do {
        n = ::write(m_fd, data, size);
    } while (n < 0 && errno == EINTR);
    return n;
}

bool PortablePty::Resize(unsigned short columns, unsigned short rows)
{
    struct winsize size {};
    size.ws_col = columns;
    size.ws_row = rows;
    return ::ioctl(m_fd, TIOCSWINSZ, &size) == 0;
}

std::optional<int> PortablePty::TryWait()
{
    int status = 0;
    if (!m_status && ::waitpid(m_pid, &status, WNOHANG) == m_pid)
        m_status = status;
    return m_status;
}

}
