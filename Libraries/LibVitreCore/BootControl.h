// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <string_view>

// The boot screen (Services/BootScreen) is one program from the first moment until the login
// screen is there. It listens to root on a socket without a file, as the disk changes
// meanwhile.
namespace Vitre::BootControl {

constexpr std::string_view Socket { "\0vitre32-boot-screen", 20 };

// "leave": another program draws from now on; the last picture stays until that one's.
// "text": the console is to be seen again.
// True once that is so, and false if there is no boot screen.
bool Tell(std::string_view command);

}
