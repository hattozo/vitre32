// SPDX-License-Identifier: BSD-2-Clause
#include "SysInfo.h"

#include <fstream>
#include <limits>
#include <string>

namespace Vitre::SysInfo {

// The next line, if it is about the processors.
static std::optional<CpuTimes> ReadLine(std::istream& in, std::string& label)
{
    if (!(in >> label) || !label.starts_with("cpu"))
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
    times.system = ticks[2] + ticks[5] + ticks[6];
    in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    return times;
}

std::optional<CpuTimes> ReadCpuTimes()
{
    std::ifstream in("/proc/stat");
    std::string label;
    return ReadLine(in, label);
}

std::vector<CpuTimes> ReadCoreTimes()
{
    std::ifstream in("/proc/stat");
    std::string label;
    ReadLine(in, label); // all together
    std::vector<CpuTimes> cores;
    while (auto const times = ReadLine(in, label))
        cores.push_back(*times);
    return cores;
}

std::optional<Memory> ReadMemory()
{
    std::ifstream in("/proc/meminfo");
    Memory memory;
    std::string key;
    std::uint64_t kib = 0;
    while (in >> key >> kib) {
        auto const bytes = kib * 1024;
        if (key == "MemTotal:")
            memory.totalBytes = bytes;
        else if (key == "MemAvailable:")
            memory.availableBytes = bytes;
        else if (key == "Cached:" || key == "Buffers:" || key == "SReclaimable:")
            memory.cachedBytes += bytes;
        else if (key == "SwapTotal:")
            memory.swapTotalBytes = bytes;
        else if (key == "SwapFree:")
            memory.swapFreeBytes = bytes;
        in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    }
    if (!memory.totalBytes || !memory.availableBytes)
        return {};
    return memory;
}

std::string CpuName()
{
    std::ifstream in("/proc/cpuinfo");
    for (std::string line; std::getline(in, line);) {
        if (!line.starts_with("model name"))
            continue;
        auto const colon = line.find(": ");
        return colon == std::string::npos ? "" : line.substr(colon + 2);
    }
    return {};
}

}
