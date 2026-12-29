// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <string>
#include <vector>

// Two parts of Vitre32 use what Qt keeps to itself, and only fit the version of Qt that they
// were built with: `Panels` (layer surfaces) and `PlatformTheme`. So they are libraries of
// their own, which are loaded when they are needed, and which RebuildQtParts can build anew
// for another Qt. All else only uses what stays the same.
namespace Vitre::QtParts {

// Raise it when PanelCalls.h or PlatformSource.h change: parts that were built on this computer
// with the older ones are then left alone.
inline constexpr int Interface = 1;

inline constexpr char const* Panels = "Panels";
inline constexpr char const* PlatformTheme = "PlatformTheme";

// Where RebuildQtParts puts them, for all users and for this one
std::vector<std::filesystem::path> RebuiltDirs(std::string const& qtVersion);

// A function of a part, for the Qt that this process runs with, or null if there is
// no part for it. The part stays loaded.
void* Find(char const* part, char const* function);

// Whether there are both. For programs without Qt, which look at the one that is installed.
struct State {
    std::string qtVersion; // that of the system; empty without any
    bool isReady { false };
};
State Look();

}
