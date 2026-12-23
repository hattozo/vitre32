// SPDX-License-Identifier: BSD-2-Clause
#include "SysInfo.h"

#include <fstream>
#include <limits>
#include <string>

namespace Serene::SysInfo {

std::optional<CpuTimes> ReadCpuTimes()
{
    std::ifstream in("/proc/stat");
    std::string label;
    if (!(in >> label) || label != "cpu")
        return {};

    // user nice system idle iowait irq softirq steal. The guest fields that
    // follow are already counted in user and nice.
    std::uint64_t ticks[8] {};
    CpuTimes times;
    for (auto& t : ticks) {
        if (!(in >> t))
            return {};
        times.total += t;
    }
    times.busy = times.total - ticks[3] - ticks[4];
    return times;
}

std::optional<Memory> ReadMemory()
{
    std::ifstream in("/proc/meminfo");
    std::optional<std::uint64_t> total;
    std::optional<std::uint64_t> available;
    std::string key;
    std::uint64_t kib = 0;
    while (in >> key >> kib) {
        if (key == "MemTotal:")
            total = kib * 1024;
        else if (key == "MemAvailable:")
            available = kib * 1024;
        if (total && available)
            return Memory { *total, *available };
        in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    }
    return {};
}

}
