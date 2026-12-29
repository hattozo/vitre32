// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <sys/types.h>

namespace Vitre {

struct ProcessInfo {
    pid_t pid { 0 };
    pid_t parent { 0 };
    std::string user;
    std::string name;
    std::string command; // with arguments; empty for parts of the kernel
    char state { '?' };  // as ps shows it: R, S, D, T, Z, I
    int threads { 1 };
    double cpuSeconds { 0 }; // used since it began
    std::uint64_t virtualBytes { 0 };
    std::uint64_t privateBytes { 0 }; // not shared with others, where that is known
};

// All processes that this user may see. ProcessListLinux.cpp reads /proc, and
// ProcessListPs.cpp asks ps(1) everywhere else.
std::vector<ProcessInfo> ReadProcesses();

// The name of a program's file, by what the kernel calls it, its arguments (separated by
// null characters) and its file, if that is known. Only for ProcessListLinux.cpp and tests.
std::string ProcessName(std::string const& kernel, std::string const& arguments, std::string const& program);

}
