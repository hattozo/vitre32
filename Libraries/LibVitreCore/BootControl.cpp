// SPDX-License-Identifier: BSD-2-Clause
#include "BootControl.h"

#ifdef __linux__
#    include <cstddef>
#    include <cstring>
#    include <sys/socket.h>
#    include <sys/time.h>
#    include <sys/un.h>
#    include <unistd.h>
#endif

namespace Vitre::BootControl {

bool Tell(std::string_view command)
{
#ifdef __linux__
    int const socket = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (socket < 0)
        return false;
    timeval const patience { 5, 0 };
    ::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, Socket.data(), Socket.size());
    char answer[8];
    bool const isDone = ::connect(socket, reinterpret_cast<sockaddr*>(&address), socklen_t(offsetof(sockaddr_un, sun_path) + Socket.size())) == 0
        && ::send(socket, command.data(), command.size(), MSG_NOSIGNAL) == ssize_t(command.size())
        && ::recv(socket, answer, sizeof answer, 0) > 0;
    ::close(socket);
    return isDone;
#else
    (void)command;
    return false;
#endif
}

}
