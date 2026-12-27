// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <string>

namespace Vitre::Logon {

// One session, from the question for the password to its end, in a process of its own:
// modules of PAM move it to another place, change its environment and may crash. It is
// told on this socket what to do (a Message, see Worker.cpp).
//
// `test` is the directory of a test, which has no root, no consoles and services of PAM of
// its own; empty otherwise.
int RunWorker(int socket, std::string const& test);

}
