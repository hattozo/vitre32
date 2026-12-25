// SPDX-License-Identifier: BSD-2-Clause
#include "XdgPaths.h"

#include "ConfigFile.h"

#include <algorithm>
#include <cstdlib>
#include <pwd.h>
#include <string_view>
#include <unistd.h>

namespace Vitre::XdgPaths {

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
fs::path StateHome() { return AbsoluteFromEnv("XDG_STATE_HOME").value_or(Home() / ".local/state"); }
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

static constexpr std::string_view s_editions[] = { "2000", "XP", "Vista", "7" };

bool IsSince(std::string_view edition)
{
    auto const current = Edition();
    return std::find(std::begin(s_editions), std::end(s_editions), current) >= std::find(std::begin(s_editions), std::end(s_editions), edition);
}

std::string Edition()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    auto const chosen = settings ? settings->Get("Shell", "Edition").value_or("") : "";
    for (auto const edition : s_editions) {
        if (chosen == edition)
            return std::string(edition);
    }
    return "2000";
}

std::string Wallpaper()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    if (auto const chosen = settings ? settings->Get("Desktop", "Wallpaper") : std::nullopt)
        return *chosen;
    auto const edition = Edition();
    if (edition != "XP" && edition != "Vista")
        return "";
    auto const path = FindResource(edition == "XP" ? "Wallpapers/Bliss.jpg" : "Wallpapers/img24.jpg");
    return path ? path->string() : "";
}

std::string EditionName() { return "Windows " + Edition(); }

std::string IconTheme()
{
    auto name = "Vitre32-" + Edition();
    return FindResource("Icons/" + name) ? name : "Vitre32";
}

std::vector<fs::path> ResourceDirs()
{
    std::vector<fs::path> dirs;
    std::error_code ec;
    if (auto imported = DataHome() / "Vitre32/Windows" / Edition(); fs::is_directory(imported, ec))
        dirs.push_back(std::move(imported));
    // One for all users, which the login screen can see, too. Never both: that one
    // is often older, and of two icon themes with the same name Qt takes the last.
    for (auto const& dir : DataDirs()) {
        if (!dirs.empty())
            break;
        if (auto imported = dir / "Vitre32/Windows" / Edition(); fs::is_directory(imported, ec))
            dirs.push_back(std::move(imported));
    }
    if (auto dir = AbsoluteFromEnv("VITRE_RES_DIR"))
        dirs.push_back(*dir);
    dirs.push_back(DataHome() / "Vitre32");
    for (auto const& dir : DataDirs())
        dirs.push_back(dir / "Vitre32");
    dirs.emplace_back(VITRE_RES_INSTALL_DIR);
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

std::string CursorTheme()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    if (auto const chosen = settings ? settings->Get("Mouse", "Pointers").value_or("") : ""; !chosen.empty())
        return chosen;
    auto const theme = IconTheme();
    auto const plain = theme + "-NoShadow";
    bool const shadow = !settings || settings->GetBool("Appearance", "CursorShadow").value_or(true);
    return !shadow && FindResource("Icons/" + plain) ? plain : theme;
}

void SetCursorEnvironment()
{
    // Setting the path replaces the usual one.
    static std::string const usual = [] {
        if (auto const* existing = std::getenv("XCURSOR_PATH"); existing && *existing)
            return std::string(existing);
        auto path = (DataHome() / "icons").string() + ":" + (Home() / ".icons").string();
        for (auto const& directory : DataDirs())
            path += ":" + (directory / "icons").string();
        return path;
    }();
    std::string path;
    for (auto const& directory : ResourceDirs())
        path += (directory / "Icons").string() + ":";
    ::setenv("XCURSOR_PATH", (path + usual).c_str(), 1);
    ::setenv("XCURSOR_THEME", CursorTheme().c_str(), 1);
    ::setenv("XCURSOR_SIZE", "24", 1);
}

}
