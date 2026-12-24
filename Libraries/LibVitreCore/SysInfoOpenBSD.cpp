// SPDX-License-Identifier: BSD-2-Clause
#include "SysInfo.h"

#include <sys/types.h>

#include <sys/sched.h>
#include <sys/sysctl.h>
#include <uvm/uvmexp.h>

namespace Vitre::SysInfo {

template<typename T>
static bool Read(int first, int second, T& value)
{
    int const mib[2] = { first, second };
    std::size_t size = sizeof(value);
    return ::sysctl(mib, 2, &value, &size, nullptr, 0) == 0;
}

std::optional<CpuTimes> ReadCpuTimes()
{
    long ticks[CPUSTATES] {};
    if (!Read(CTL_KERN, KERN_CPTIME, ticks))
        return {};
    CpuTimes times;
    for (long t : ticks)
        times.total += static_cast<std::uint64_t>(t);
    times.busy = times.total - static_cast<std::uint64_t>(ticks[CP_IDLE]);
    return times;
}

std::optional<Memory> ReadMemory()
{
    struct uvmexp uvm {};
    if (!Read(CTL_VM, VM_UVMEXP, uvm))
        return {};
    auto const pageSize = static_cast<std::uint64_t>(uvm.pagesize);
    return Memory { std::uint64_t(uvm.npages) * pageSize,
        (std::uint64_t(uvm.free) + std::uint64_t(uvm.inactive)) * pageSize };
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
