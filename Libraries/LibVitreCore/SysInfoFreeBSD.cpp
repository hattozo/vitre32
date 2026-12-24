// SPDX-License-Identifier: BSD-2-Clause
#include "SysInfo.h"

#include <sys/types.h>

#include <sys/resource.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace Vitre::SysInfo {

template<typename T>
static bool Read(char const* name, T& value)
{
    std::size_t size = sizeof(value);
    return ::sysctlbyname(name, &value, &size, nullptr, 0) == 0 && size == sizeof(value);
}

std::optional<CpuTimes> ReadCpuTimes()
{
    long ticks[CPUSTATES] {};
    if (!Read("kern.cp_time", ticks))
        return {};
    CpuTimes times;
    for (long t : ticks)
        times.total += static_cast<std::uint64_t>(t);
    times.busy = times.total - static_cast<std::uint64_t>(ticks[CP_IDLE]);
    return times;
}

std::optional<Memory> ReadMemory()
{
    unsigned long physical = 0;
    unsigned freePages = 0;
    unsigned inactivePages = 0;
    if (!Read("hw.physmem", physical) || !Read("vm.stats.vm.v_free_count", freePages)
        || !Read("vm.stats.vm.v_inactive_count", inactivePages))
        return {};
    auto const pageSize = static_cast<std::uint64_t>(::getpagesize());
    return Memory { physical, (std::uint64_t(freePages) + inactivePages) * pageSize };
}

std::vector<CpuTimes> ReadCoreTimes() { return {}; }

std::string CpuName()
{
    int const name[] = { CTL_HW, HW_MODEL };
    char model[256] {};
    std::size_t size = sizeof(model) - 1;
    return ::sysctl(name, 2, model, &size, nullptr, 0) == 0 ? model : "";
}

}
