// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace Vitre32 {

// A child process on a pseudo-terminal, for Linux and the BSDs.
class PortablePty {
public:
    struct Options {
        std::vector<std::string> arguments;             // arguments[0] is looked up in PATH
        std::map<std::string, std::string> environment; // added to the current environment
        std::string workingDirectory;                   // empty: inherit
        unsigned short columns { 80 };
        unsigned short rows { 24 };
    };

    // Returns null and fills in `error` if the program could not be started.
    static std::unique_ptr<PortablePty> Spawn(Options const&, std::string& error);

    // Hangs up the terminal, and sends SIGHUP to a child that is still running.
    ~PortablePty();
    PortablePty(PortablePty const&) = delete;
    PortablePty& operator=(PortablePty const&) = delete;

    // Non-blocking and close-on-exec. Watch it with the caller's event loop.
    int MasterFd() const { return m_fd; }
    pid_t Pid() const { return m_pid; }

    // Like read(2) and write(2), but retried on EINTR. Once the terminal is
    // closed, Read() gives 0 on every platform (Linux itself reports EIO).
    ssize_t Read(char* buffer, std::size_t size);
    ssize_t Write(char const* data, std::size_t size);

    bool Resize(unsigned short columns, unsigned short rows);

    // The wait status once the child has exited. Never blocks.
    std::optional<int> TryWait();

private:
    PortablePty(int fd, pid_t pid)
        : m_fd(fd)
        , m_pid(pid)
    {
    }

    int m_fd;
    pid_t m_pid;
    std::optional<int> m_status;
};

}
