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

bool ShowsNetwork()
{
    return ConfigFile::Load(SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "ShowNetwork").value_or(Edition() != "2000");
}

std::string Edition()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    auto const chosen = settings ? settings->Get("Shell", "Edition").value_or("") : "";
    bool const isKnown = std::find(std::begin(s_editions), std::end(s_editions), chosen) != std::end(s_editions);
    // Only Windows 2000 works without its ISO, with free icons.
    return isKnown && (chosen == s_editions[0] || FindImport(chosen)) ? chosen : std::string(s_editions[0]);
}

std::optional<fs::path> FindImport(std::string const& edition)
{
    if (edition.empty() || edition.find('/') != std::string::npos || edition[0] == '.')
        return {};
    auto directories = DataDirs();
    directories.insert(directories.begin(), DataHome());
    std::error_code ec;
    for (auto const& directory : directories) {
        if (auto import = directory / "Vitre32/Windows" / edition; fs::is_regular_file(import / "Manifest.ini", ec))
            return import;
    }
    return {};
}

std::string Wallpaper()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    if (auto const chosen = settings ? settings->Get("Desktop", "Wallpaper") : std::nullopt)
        return *chosen;
    auto const edition = Edition();
    if (edition == "2000")
        return "";
    auto const path = FindResource(edition == "XP" ? "Wallpapers/Bliss.jpg" : edition == "Vista" ? "Wallpapers/img24.jpg" : "Wallpapers/img0.jpg");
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
    // Only one import, and never also the one for all users: that is often older,
    // and of two icon themes with the same name Qt takes the last.
    if (auto import = FindImport(Edition()))
        dirs.push_back(std::move(*import));
    if (auto dir = AbsoluteFromEnv("VITRE_RES_DIR"))
        dirs.push_back(*dir);
    dirs.push_back(DataHome() / "Vitre32");
    // Tests must not pass only because Vitre32 is installed, too.
    if (std::getenv("VITRE_TEST_NOT_INSTALLED"))
        return dirs;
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
    // A new version of Vitre32 repeats the import in the background, for the next session. What
    // only that has can be seen at once, except icons, whose theme would be there twice.
    if (auto prepared = DataHome() / "Vitre32/NextImport" / Edition(); *relative.begin() != "Icons" && fs::is_regular_file(prepared / "Manifest.ini", ec)) {
        if (auto path = prepared / relative; fs::exists(path, ec))
            return path;
    }
    return {};
}

std::string CursorTheme()
{
    auto const settings = ConfigFile::Load(SettingsFile());
    auto const chosen = settings ? settings->Get("Mouse", "Pointers").value_or("") : "";
    auto theme = IconTheme();
    if (chosen == ClassicPointers) {
        // Those from before Windows Vista. The versions before have no others.
        if (FindResource("Icons/" + theme + "-Classic"))
            theme += "-Classic";
    } else if (!chosen.empty()) {
        return chosen;
    }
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
