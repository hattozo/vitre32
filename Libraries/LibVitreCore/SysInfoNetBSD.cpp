// SPDX-License-Identifier: BSD-2-Clause
#include "SysInfo.h"

#include <sys/param.h>

#include <sys/sched.h>
#include <sys/sysctl.h>
#include <uvm/uvm_extern.h>

namespace Vitre::SysInfo {

std::optional<CpuTimes> ReadCpuTimes()
{
    std::uint64_t ticks[CPUSTATES] {};
    std::size_t size = sizeof(ticks);
    if (::sysctlbyname("kern.cp_time", ticks, &size, nullptr, 0) != 0)
        return {};
    CpuTimes times;
    for (auto t : ticks)
        times.total += t;
    times.busy = times.total - ticks[CP_IDLE];
    return times;
}

std::optional<Memory> ReadMemory()
{
    int const mib[2] = { CTL_VM, VM_UVMEXP2 };
    struct uvmexp_sysctl uvm {};
    std::size_t size = sizeof(uvm);
    if (::sysctl(mib, 2, &uvm, &size, nullptr, 0) != 0)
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
