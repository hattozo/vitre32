// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <optional>

// System metrics. Each platform implements these in SysInfo<Platform>.cpp.
namespace Serene::SysInfo {

// Counters since boot, in platform-specific ticks. Compare two samples.
struct CpuTimes {
    std::uint64_t busy { 0 };
    std::uint64_t total { 0 };
};

struct Memory {
    std::uint64_t totalBytes { 0 };
    std::uint64_t availableBytes { 0 };
};

std::optional<CpuTimes> ReadCpuTimes();
std::optional<Memory> ReadMemory();

// Fraction of CPU time spent busy between two samples, from 0 to 1.
inline double CpuUsage(CpuTimes const& before, CpuTimes const& after)
{
    if (after.total <= before.total || after.busy <= before.busy)
        return 0;
    double const usage = double(after.busy - before.busy) / double(after.total - before.total);
    return usage < 1 ? usage : 1;
}

}
