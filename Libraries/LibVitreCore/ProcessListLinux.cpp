// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessList.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <map>
#include <pwd.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

static std::string ReadFile(std::string const& path, std::size_t limit = 8192)
{
    int const fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return {};
    std::string text(limit, '\0');
    auto const count = ::read(fd, text.data(), text.size());
    ::close(fd);
    text.resize(count > 0 ? std::size_t(count) : 0);
    return text;
}

static std::string const& UserName(uid_t id)
{
    // Never destroyed, as a thread may still read while the program ends
    static auto& s_names = *new std::map<uid_t, std::string>;
    auto const [it, isNew] = s_names.try_emplace(id);
    if (isNew) {
        auto const* user = ::getpwuid(id);
        it->second = user ? user->pw_name : std::to_string(id);
    }
    return it->second;
}

std::vector<ProcessInfo> ReadProcesses()
{
    static double const s_ticks = double(::sysconf(_SC_CLK_TCK));
    static auto const s_page = std::uint64_t(::sysconf(_SC_PAGESIZE));
    std::vector<ProcessInfo> processes;
    std::error_code error;
    for (std::filesystem::directory_iterator it("/proc", error), end; !error && it != end; it.increment(error)) {
        auto const number = it->path().filename().string();
        ProcessInfo process;
        if (auto const [last, failed] = std::from_chars(number.data(), number.data() + number.size(), process.pid);
            failed != std::errc() || last != number.data() + number.size())
            continue;
        // It may end at any moment.
        auto const directory = it->path().string();
        struct stat info {};
        auto const stat = ReadFile(directory + "/stat");
        auto const open = stat.find('(');
        auto const close = stat.rfind(')'); // the name can contain those, too
        if (open == std::string::npos || close == std::string::npos || ::stat(directory.c_str(), &info) != 0)
            continue;
        process.name = stat.substr(open + 1, close - open - 1);
        process.user = UserName(info.st_uid);
        std::istringstream fields(stat.substr(close + 1));
        std::string skipped;
        std::uint64_t userTime = 0;
        std::uint64_t systemTime = 0;
        fields >> process.state >> process.parent;
        for (int i = 5; i < 14; ++i)
            fields >> skipped;
        fields >> userTime >> systemTime;
        for (int i = 16; i < 20; ++i)
            fields >> skipped;
        fields >> process.threads;
        process.cpuSeconds = double(userTime + systemTime) / s_ticks;

        std::istringstream memory(ReadFile(directory + "/statm"));
        std::uint64_t size = 0;
        std::uint64_t resident = 0;
        std::uint64_t shared = 0;
        memory >> size >> resident >> shared;
        process.virtualBytes = size * s_page;
        process.privateBytes = (resident - std::min(resident, shared)) * s_page;

        process.command = ReadFile(directory + "/cmdline");
        while (!process.command.empty() && process.command.back() == '\0')
            process.command.pop_back();
        // The kernel cuts names after 15 characters.
        if (process.name.size() == 15) {
            auto const program = process.command.substr(0, process.command.find('\0'));
            if (auto const name = program.substr(program.rfind('/') + 1); name.starts_with(process.name))
                process.name = name;
        }
        std::replace(process.command.begin(), process.command.end(), '\0', ' ');
        processes.push_back(std::move(process));
    }
    return processes;
}

}
