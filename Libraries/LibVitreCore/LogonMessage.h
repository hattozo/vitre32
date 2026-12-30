// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace Vitre::Logon {

// What LogonManager says to its workers, to the login screen and to programs that want to
// switch users: a few texts in one packet (SOCK_SEQPACKET), each with a zero at its end.
//
// The login screen says:                 and hears:
//   login USER                             ask secret|visible TEXT
//   answer TEXT                            tell TEXT
//   automatic                              (for whoever $VITRE_AUTO_LOGON names, once)
//   blank USER                             blank USER yes|no whether there is no password
//   cancel                                 refused           the name or password is wrong
//   start COUNT ARGUMENT... NAME=VALUE...  failed WHY
//                                          ready             "start" may follow
//                                          cancelled         nothing of before comes any more
//                                          started           the login screen has to end now
using Message = std::vector<std::string>;

// Where LogonManager waits for "Switch User"
constexpr char SwitchSocket[] = "/run/vitre32-logon/switch";

constexpr std::size_t LongestMessage = 65536;

bool Send(int socket, Message const&);
// Nothing if the other side has gone or nothing is there, which `isOpen` tells apart. A
// broken packet is an empty message.
std::optional<Message> Receive(int socket, bool* isOpen = nullptr);

int Listen(std::string const& path, unsigned mode); // -1 if that fails
int Connect(std::string const& path);

// Overwrites a password before it is freed.
void Wipe(std::string&);

}
