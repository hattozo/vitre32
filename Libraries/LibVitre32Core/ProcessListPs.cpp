// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessList.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace Vitre32 {

// 12:34.56, 1:02:03 or 1-02:03:04
static double Seconds(std::string const& text)
{
    double total = 0;
    double days = 0;
    std::string part;
    for (char c : text + ':') {
        if (c == '-') {
            days = std::atof(part.c_str());
            part.clear();
        } else if (c == ':') {
            total = total * 60 + std::atof(part.c_str());
            part.clear();
        } else {
            part += c;
        }
    }
    return total + days * 24 * 3600;
}

std::vector<ProcessInfo> ReadProcesses()
{
    auto* pipe = ::popen("LC_ALL=C ps -axww -o pid= -o ppid= -o user= -o state= -o vsz= -o rss= -o time= -o args= 2>/dev/null", "r");
    if (!pipe)
        return {};
    std::string output;
    std::array<char, 4096> buffer;
    while (auto const count = std::fread(buffer.data(), 1, buffer.size(), pipe))
        output.append(buffer.data(), count);
    ::pclose(pipe);

    std::vector<ProcessInfo> processes;
    std::istringstream lines(output);
    for (std::string line; std::getline(lines, line);) {
        std::istringstream fields(line);
        ProcessInfo process;
        std::string state;
        std::string time;
        std::uint64_t size = 0;
        std::uint64_t resident = 0;
        if (!(fields >> process.pid >> process.parent >> process.user >> state >> size >> resident >> time))
            continue;
        std::getline(fields >> std::ws, process.command);
        process.state = state.front();
        process.virtualBytes = size * 1024;
        process.privateBytes = resident * 1024;
        process.cpuSeconds = Seconds(time);
        auto const program = process.command.substr(0, process.command.find(' '));
        process.name = program.substr(program.rfind('/') + 1);
        processes.push_back(std::move(process));
    }
    return processes;
}

}
