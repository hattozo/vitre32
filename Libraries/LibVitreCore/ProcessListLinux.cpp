// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessList.h"

#include <algorithm>
#include <cctype>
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

std::string ProcessName(std::string const& kernel, std::string const& arguments, std::string const& program)
{
    auto const nameOf = [](std::string_view path, char const* separators = "/") { return std::string(path.substr(path.find_last_of(separators) + 1)); };
    auto const first = arguments.substr(0, arguments.find('\0'));
    // Wine puts the program of Windows there, some with all of its arguments in one.
    for (std::size_t at = 0; at + 4 <= first.size(); ++at) {
        static constexpr std::string_view ending = ".exe";
        bool const isEnd = at + 4 == first.size() || first[at + 4] == ' ' || first[at + 4] == '"';
        if (isEnd && std::equal(ending.begin(), ending.end(), first.begin() + std::ptrdiff_t(at), [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); }))
            return nameOf(std::string_view(first).substr(0, at + 4), "/\\");
    }
    // The kernel cuts names after 15 characters. For a script, the first argument is what runs it.
    for (std::size_t begin = 0, i = 0; i < 3 && begin < arguments.size(); ++i) {
        auto const end = std::min(arguments.find('\0', begin), arguments.size());
        if (auto name = nameOf(std::string_view(arguments).substr(begin, end - begin)); !kernel.empty() && name.starts_with(kernel) && (name == kernel || kernel.size() == 15))
            return name;
        begin = end + 1;
    }
    // A program can call its first thread as it likes, and many say "Main".
    auto name = nameOf(program);
    if (auto const at = name.rfind(" (deleted)"); at != std::string::npos)
        name.resize(at);
    // These run other programs, which have told the kernel their name.
    if (name.empty() || name.starts_with("wine") || name.starts_with("ld-") || name.starts_with("qemu-") || kernel.starts_with('('))
        return kernel;
    return name;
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
        std::error_code unknown; // others' programs can't be read
        auto const program = std::filesystem::read_symlink(directory + "/exe", unknown);
        process.name = ProcessName(process.name, process.command, program.string());
        std::replace(process.command.begin(), process.command.end(), '\0', ' ');
        processes.push_back(std::move(process));
    }
    return processes;
}

}
