// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre::XdgPaths {

std::filesystem::path Home();
std::filesystem::path ConfigHome();
std::filesystem::path DataHome();
std::filesystem::path StateHome();
std::vector<std::filesystem::path> DataDirs();

// Vitre32's user settings: $XDG_CONFIG_HOME/Vitre32/Settings.ini
std::filesystem::path SettingsFile();

// The version of Windows to look like: 2000, XP, Vista or 7, from [Shell] Edition.
// Always 2000 if the ISO of the chosen one was never imported.
std::string Edition();
// Where the artwork of a version is that ImportWindows took from its ISO: the
// user's own, or else the one for all users. None without an import.
std::optional<std::filesystem::path> FindImport(std::string const& edition);
// Whether that is this version or a later one: IsSince("Vista")
bool IsSince(std::string_view edition);
// Whether our own taskbar shows the network ([Taskbar] ShowNetwork), by default only since
// Windows XP. It then also does what nm-applet would.
bool ShowsNetwork();
// "Windows 2000", for texts that say what the desktop looks like.
std::string EditionName();
// The icon theme with the artwork of that version, which falls back to "Vitre32"
// for anything it lacks. That one also stands in if nothing was imported.
std::string IconTheme();
// The same, or one with cursors that have no shadow: [Appearance] CursorShadow.
// The user may also choose another: [Mouse] Pointers.
// "Classic" stands for those that Windows has without any scheme.
inline constexpr char const* ClassicPointers = "Classic";
std::string CursorTheme();

// [Desktop] Wallpaper, or that of the version of Windows if the user has never
// chosen. Empty for none.
std::string Wallpaper();

// Directories that may hold Vitre32's resources, highest priority first: what
// ImportWindows made of the user's ISO, $VITRE_RES_DIR, the user's data directory, the system data directories and
// the install prefix.
std::vector<std::filesystem::path> ResourceDirs();
// Cursors are drawn by the compositor, Xwayland and many programs, which all
// find those of IconTheme() through the environment that this sets.
void SetCursorEnvironment();
std::optional<std::filesystem::path> FindResource(std::filesystem::path const& relative);

}
