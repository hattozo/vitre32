// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibSereneCore/ProcessList.h>

#include <algorithm>
#include <unistd.h>

TEST(FindsItself)
{
    auto const processes = Serene::ReadProcesses();
    auto const it = std::find_if(processes.begin(), processes.end(), [](auto const& process) { return process.pid == ::getpid(); });
    CHECK(it != processes.end());
    if (it == processes.end())
        return;
    CHECK(it->parent == ::getppid());
    CHECK(it->name == "TestProcessListPs");
    CHECK(it->virtualBytes > it->privateBytes && it->privateBytes > 0);
}
