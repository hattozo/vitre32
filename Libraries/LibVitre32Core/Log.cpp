// SPDX-License-Identifier: BSD-2-Clause
#include "Log.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace Vitre32 {

void Log(LogLevel level, std::string_view component, std::string_view message)
{
    static bool const debugEnabled = std::getenv("VITRE32_DEBUG") != nullptr;
    if (level == LogLevel::Debug && !debugEnabled)
        return;

    static constexpr char const* names[] = { "debug", "info", "warning", "error" };
    std::string line(component);
    line += ": ";
    line += names[static_cast<int>(level)];
    line += ": ";
    line += message;
    line += '\n';
    // One write, so that lines from several processes don't interleave.
    std::fwrite(line.data(), 1, line.size(), stderr);
}

}
