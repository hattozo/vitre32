// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <optional>
#include <vector>

namespace Vitre32::XdgPaths {

std::filesystem::path Home();
std::filesystem::path ConfigHome();
std::filesystem::path DataHome();
std::vector<std::filesystem::path> DataDirs();

// Vitre32's user settings: $XDG_CONFIG_HOME/Vitre32/Settings.ini
std::filesystem::path SettingsFile();

// Directories that may hold Vitre32's resources, highest priority first:
// $VITRE32_RES_DIR, the user's data directory, the system data directories and
// the install prefix.
std::vector<std::filesystem::path> ResourceDirs();
std::optional<std::filesystem::path> FindResource(std::filesystem::path const& relative);

}
