// SPDX-License-Identifier: BSD-2-Clause
#include "XdgPaths.h"

#include <cstdlib>
#include <pwd.h>
#include <string_view>
#include <unistd.h>

namespace Vitre32::XdgPaths {

namespace fs = std::filesystem;

// The XDG specification says to ignore relative paths.
static std::optional<fs::path> AbsoluteFromEnv(char const* name)
{
    if (auto const* value = std::getenv(name); value && value[0] == '/')
        return fs::path(value);
    return {};
}

fs::path Home()
{
    if (auto home = AbsoluteFromEnv("HOME"))
        return *home;
    if (auto const* pw = ::getpwuid(::getuid()); pw && pw->pw_dir)
        return pw->pw_dir;
    return "/";
}

fs::path ConfigHome() { return AbsoluteFromEnv("XDG_CONFIG_HOME").value_or(Home() / ".config"); }
fs::path DataHome() { return AbsoluteFromEnv("XDG_DATA_HOME").value_or(Home() / ".local/share"); }

std::vector<fs::path> DataDirs()
{
    auto const* env = std::getenv("XDG_DATA_DIRS");
    std::string_view rest = env && *env ? env : "/usr/local/share:/usr/share";
    std::vector<fs::path> dirs;
    while (!rest.empty()) {
        auto const end = rest.find(':');
        auto const dir = rest.substr(0, end);
        if (dir.starts_with('/'))
            dirs.emplace_back(dir);
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
    }
    return dirs;
}

fs::path SettingsFile() { return ConfigHome() / "Vitre32/Settings.ini"; }

std::vector<fs::path> ResourceDirs()
{
    std::vector<fs::path> dirs;
    if (auto dir = AbsoluteFromEnv("VITRE32_RES_DIR"))
        dirs.push_back(*dir);
    dirs.push_back(DataHome() / "Vitre32");
    for (auto const& dir : DataDirs())
        dirs.push_back(dir / "Vitre32");
    dirs.emplace_back(VITRE32_RES_INSTALL_DIR);
    return dirs;
}

std::optional<fs::path> FindResource(fs::path const& relative)
{
    std::error_code ec;
    for (auto const& dir : ResourceDirs()) {
        if (auto path = dir / relative; fs::exists(path, ec))
            return path;
    }
    return {};
}

}
