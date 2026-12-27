// SPDX-License-Identifier: BSD-2-Clause
#include "LogonMessage.h"

#include <cerrno>
#include <cstring>
#include <memory>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace Vitre::Logon {

void Wipe(std::string& text)
{
    for (auto& c : text)
        *const_cast<char volatile*>(&c) = 0;
    text.clear();
}

bool Send(int socket, Message const& message)
{
    std::size_t size = 0;
    for (auto const& text : message)
        size += text.size() + 1;
    if (socket < 0 || size == 0 || size > LongestMessage)
        return false;
    std::string packet;
    packet.reserve(size); // so that no copy of a password stays behind
    for (auto const& text : message) {
        if (text.find('\0') != std::string::npos) {
            Wipe(packet);
            return false;
        }
        packet += text;
        packet += '\0';
    }
    ssize_t sent = -1;
    do {
        sent = ::send(socket, packet.data(), packet.size(), MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    Wipe(packet);
    return sent == ssize_t(size);
}

std::optional<Message> Receive(int socket, bool* isOpen)
{
    auto const buffer = std::make_unique<char[]>(LongestMessage);
    iovec part { buffer.get(), LongestMessage };
    msghdr header {};
    header.msg_iov = &part;
    header.msg_iovlen = 1;
    ssize_t size = -1;
    do {
        size = ::recvmsg(socket, &header, 0);
    } while (size < 0 && errno == EINTR);
    if (isOpen)
        *isOpen = size > 0 || (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
    if (size <= 0)
        return std::nullopt;
    Message message;
    if (!(header.msg_flags & MSG_TRUNC) && buffer[std::size_t(size) - 1] == '\0') {
        for (char const *text = buffer.get(), *end = text + size; text < end; text += message.back().size() + 1)
            message.emplace_back(text);
    }
    ::explicit_bzero(buffer.get(), std::size_t(size));
    return message;
}

static bool SetAddress(sockaddr_un& address, std::string const& path)
{
    address = {};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof address.sun_path)
        return false;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    return true;
}

int Listen(std::string const& path, unsigned mode)
{
    sockaddr_un address;
    if (!SetAddress(address, path))
        return -1;
    int const socket = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (socket < 0)
        return -1;
    ::unlink(path.c_str());
    // Nobody else may connect before the owner and the mode are right.
    auto const before = ::umask(0177);
    bool const isBound = ::bind(socket, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0;
    ::umask(before);
    if (!isBound || ::chmod(path.c_str(), mode_t(mode)) != 0 || ::listen(socket, 8) != 0) {
        ::close(socket);
        return -1;
    }
    return socket;
}

int Connect(std::string const& path)
{
    sockaddr_un address;
    if (!SetAddress(address, path))
        return -1;
    int const socket = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (socket >= 0 && ::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
        ::close(socket);
        return -1;
    }
    return socket;
}

}
