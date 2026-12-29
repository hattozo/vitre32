// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopEntry.h"

#include "Language.h"
#include "XdgPaths.h"

#include <sstream>
#include <algorithm>
#include <cstdlib>
#include <set>
#include <strings.h>
#include <unistd.h>

namespace Vitre {

static constexpr std::string_view s_section = "Desktop Entry";

static std::vector<std::string> SplitList(std::string_view text)
{
    std::vector<std::string> items;
    while (!text.empty()) {
        auto const end = text.find(';');
        if (auto const item = text.substr(0, end); !item.empty())
            items.emplace_back(item);
        text = end == std::string_view::npos ? std::string_view {} : text.substr(end + 1);
    }
    return items;
}

static std::string Unescape(std::string_view text)
{
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            result += text[i];
            continue;
        }
        switch (text[++i]) {
        case 's':
            result += ' ';
            break;
        case 'n':
            result += '\n';
            break;
        case 't':
            result += '\t';
            break;
        case 'r':
            result += '\r';
            break;
        case '\\':
            result += '\\';
            break;
        default:
            result += '\\';
            result += text[i];
        }
    }
    return result;
}

// de_AT.UTF-8 looks for Name[de_AT], then Name[de], then Name.
static std::string Translated(ConfigFile const& file, std::string const& key, std::string locale, std::string_view section = s_section)
{
    locale = locale.substr(0, locale.find_first_of(".@"));
    for (auto const& name : { locale, locale.substr(0, locale.find('_')) }) {
        if (name.empty())
            continue;
        if (auto value = file.Get(section, key + '[' + name + ']'))
            return Unescape(*value);
    }
    return Unescape(file.Get(section, key).value_or(""));
}

static bool IsInstalled(std::string const& program)
{
    if (program.starts_with('/'))
        return ::access(program.c_str(), X_OK) == 0;
    auto const* path = std::getenv("PATH");
    std::string_view rest = path ? path : "/usr/local/bin:/usr/bin:/bin";
    while (!rest.empty()) {
        auto const end = rest.find(':');
        if (::access((std::string(rest.substr(0, end)) + '/' + program).c_str(), X_OK) == 0)
            return true;
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
    }
    return false;
}

std::optional<DesktopEntry> DesktopEntry::FromConfig(ConfigFile const& file, std::string id, std::string const& locale)
{
    auto const get = [&](std::string_view key) { return Unescape(file.Get(s_section, key).value_or("")); };
    if (get("Type") != "Application" || file.GetBool(s_section, "Hidden") == true)
        return {};
    if (auto const program = get("TryExec"); !program.empty() && !IsInstalled(program))
        return {};

    DesktopEntry entry;
    entry.id = std::move(id);
    entry.name = Translated(file, "Name", locale);
    entry.comment = Translated(file, "Comment", locale);
    entry.exec = get("Exec");
    entry.icon = get("Icon");
    // What later versions call it. Both are for Vista and later without a name of its own.
    for (auto const* edition : { "7", "Vista", "XP" }) {
        if (auto const name = Translated(file, std::string("X-Vitre32-Name-") + edition, locale); !name.empty() && XdgPaths::IsSince(edition)) {
            entry.name = name;
            break;
        }
    }
    // Those of ours are in English in their files.
    if (entry.id.starts_with("org.vitre32.") && !Language().empty()) {
        entry.name = Vitre::Translated(entry.name);
        if (!entry.comment.empty())
            entry.comment = Vitre::Translated(entry.comment);
    }
    // Of programs of ours that have another one since then
    if (auto const own = get("X-Vitre32-Icon-Vista"); !own.empty() && XdgPaths::IsSince("Vista"))
        entry.icon = own;
    entry.workingDirectory = get("Path");
    entry.windowClass = get("StartupWMClass");
    // Those that are other programs there
    if (auto const own = get("X-Vitre32-WMClass-Vista"); !own.empty() && XdgPaths::IsSince("Vista"))
        entry.windowClass = own;
    entry.categories = SplitList(get("Categories"));
    entry.mimeTypes = SplitList(get("MimeType"));
    entry.terminal = file.GetBool(s_section, "Terminal").value_or(false);
    if (entry.name.empty() || entry.exec.empty())
        return {};

    auto const only = SplitList(get("OnlyShowIn"));
    auto const except = SplitList(get("NotShowIn"));
    // Programs of ours that only later versions of Windows had
    auto const since = get("X-Vitre32-Since");
    auto const before = get("X-Vitre32-Before");
    // or that only came with an import
    auto const needs = get("X-Vitre32-Needs");
    entry.isOfOtherVersion = (!since.empty() && !XdgPaths::IsSince(since)) || (!before.empty() && XdgPaths::IsSince(before));
    entry.hidden = (!needs.empty() && !XdgPaths::FindResource(needs)) || file.GetBool(s_section, "NoDisplay").value_or(false) || entry.isOfOtherVersion
        || (!only.empty() && std::find(only.begin(), only.end(), "Vitre32") == only.end())
        || std::find(except.begin(), except.end(), "Vitre32") != except.end();
    return entry;
}

bool DesktopEntry::IsInControlPanel() const
{
    if (!HasCategory("Settings") || isOfOtherVersion)
        return false;
    // Vitre32's own are hidden from the start menu, as they are there.
    if (id.starts_with("org.vitre32."))
        return true;
    if (hidden || HasCategory("PackageManager"))
        return false;
    auto const command = Command();
    auto const program = command.empty() ? "" : std::filesystem::path(command.front()).filename().string();
    for (auto const* other : { "systemsettings", "kcmshell", "gnome-control-center", "gnome-tweaks", "xfce4-", "xfdesktop-", "xfwm4-", "lxqt-", "obconf", "cinnamon-settings", "mate-", "cosmic-settings", "budgie-", "plasma-" }) {
        if (program.starts_with(other))
            return false;
    }
    return true;
}

bool DesktopEntry::HasCategory(std::string_view category) const
{
    return std::find(categories.begin(), categories.end(), category) != categories.end();
}

std::vector<std::string> DesktopEntry::Command(std::vector<std::string> const& files) const
{
    std::vector<std::string> words;
    std::string word;
    bool inWord = false;
    bool quoted = false;
    bool drop = false; // the word is a placeholder for files, which there are none of
    auto const finish = [&] {
        if (inWord && !(drop && word.empty()))
            words.push_back(word);
        word.clear();
        inWord = drop = false;
    };

    for (std::size_t i = 0; i < exec.size(); ++i) {
        char const c = exec[i];
        if (quoted && c == '\\' && i + 1 < exec.size()) {
            word += exec[++i];
        } else if (c == '"') {
            quoted = !quoted;
            inWord = true;
        } else if (!quoted && (c == ' ' || c == '\t')) {
            finish();
        } else if (c == '%' && i + 1 < exec.size()) {
            inWord = true;
            switch (exec[++i]) {
            case '%':
                word += '%';
                break;
            case 'c':
                word += name;
                break;
            case 'k':
                word += path.string();
                break;
            case 'i':
                if (!icon.empty()) {
                    words.push_back("--icon");
                    word = icon;
                } else {
                    drop = true;
                }
                break;
            case 'f':
            case 'u':
                if (files.empty())
                    drop = true;
                else
                    word += files.front();
                break;
            case 'F':
            case 'U':
                // These stand alone, and become one argument for each file.
                for (std::size_t file = 0; file + 1 < files.size(); ++file)
                    words.push_back(files[file]);
                if (files.empty())
                    drop = true;
                else
                    word += files.back();
                break;
            default:
                drop = true;
            }
        } else {
            word += c;
            inWord = true;
        }
    }
    if (quoted)
        return {};
    finish();
    return words;
}

std::vector<std::filesystem::path> ApplicationDirs()
{
    std::vector<std::filesystem::path> dirs { XdgPaths::DataHome() / "applications" };
    for (auto const& dir : XdgPaths::DataDirs())
        dirs.push_back(dir / "applications");
    return dirs;
}

static std::string Locale()
{
    if (!Language().empty())
        return Language();
    std::string locale;
    for (auto const* name : { "LC_ALL", "LC_MESSAGES", "LANG" }) {
        if (auto const* value = std::getenv(name); value && *value) {
            locale = value;
            break;
        }
    }
    return locale;
}

std::vector<DesktopEntry::Action> DesktopEntry::Actions() const
{
    std::vector<Action> actions;
    auto const file = ConfigFile::Load(path);
    if (!file)
        return actions;
    for (auto const& action : SplitList(file->Get(s_section, "Actions").value_or(""))) {
        auto const section = "Desktop Action " + action;
        auto program = *this;
        program.exec = Unescape(file->Get(section, "Exec").value_or(""));
        auto const title = Translated(*file, "Name", Locale(), section);
        if (auto command = program.Command(); !command.empty() && !title.empty())
            actions.push_back({ title, std::move(command) });
    }
    return actions;
}

std::vector<DesktopEntry> LoadDesktopEntries()
{
    namespace fs = std::filesystem;
    auto const locale = Locale();

    std::vector<DesktopEntry> entries;
    std::set<std::string> seen;
    for (auto const& dir : ApplicationDirs()) {
        std::error_code ec;
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (it->path().extension() != ".desktop")
                continue;
            // Subdirectories become part of the id: kde/a.desktop is kde-a.desktop.
            auto id = it->path().lexically_relative(dir).string();
            std::replace(id.begin(), id.end(), '/', '-');
            // Even a hidden entry replaces those that follow.
            if (!seen.insert(id).second)
                continue;
            auto const file = ConfigFile::Load(it->path());
            if (!file)
                continue;
            if (auto entry = DesktopEntry::FromConfig(*file, id, locale)) {
                entry->path = it->path();
                entries.push_back(std::move(*entry));
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](auto const& a, auto const& b) {
        int const order = ::strcasecmp(a.name.c_str(), b.name.c_str());
        return order ? order < 0 : a.id < b.id;
    });
    return entries;
}

std::vector<DesktopEntry> LoadAutostart()
{
    namespace fs = std::filesystem;
    std::vector<fs::path> directories { XdgPaths::ConfigHome() / "autostart" };
    auto const* system = std::getenv("XDG_CONFIG_DIRS");
    std::istringstream list(system && *system ? system : "/etc/xdg");
    for (std::string directory; std::getline(list, directory, ':');) {
        if (directory.starts_with('/'))
            directories.push_back(fs::path(directory) / "autostart");
    }
    std::vector<DesktopEntry> entries;
    std::set<std::string> seen;
    for (auto const& directory : directories) {
        std::vector<fs::path> files;
        std::error_code ec;
        for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() == ".desktop")
                files.push_back(it->path());
        }
        std::sort(files.begin(), files.end());
        for (auto const& path : files) {
            auto const id = path.filename().string();
            // Even one that is turned off replaces that of the system.
            if (!seen.insert(id).second)
                continue;
            auto file = ConfigFile::Load(path);
            // Other desktops write this one, too.
            if (!file || file->GetBool(s_section, "X-GNOME-Autostart-enabled") == false)
                continue;
            if (file->Get(s_section, "Name").value_or("").empty())
                file->Set(s_section, "Name", id);
            // Not to be in a menu says nothing here.
            file->Remove(s_section, "NoDisplay");
            if (auto entry = DesktopEntry::FromConfig(*file, id, ""); entry && !entry->hidden)
                entries.push_back(std::move(*entry));
        }
    }
    return entries;
}

DesktopEntry const* FindEntryForWindow(std::vector<DesktopEntry> const& entries, std::string_view appId)
{
    if (appId.empty())
        return nullptr;
    auto const equal = [](std::string_view a, std::string_view b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(),
            [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
    };
    static constexpr std::string_view suffix = ".desktop";
    auto const name = [](DesktopEntry const& entry) {
        std::string_view const id = entry.id;
        return id.ends_with(suffix) ? id.substr(0, id.size() - suffix.size()) : id;
    };
    for (auto const& entry : entries) {
        if (name(entry) == appId)
            return &entry;
    }
    for (auto const& entry : entries) {
        if (equal(entry.windowClass, appId))
            return &entry;
    }
    // "thunar" for "org.xfce.thunar.desktop".
    for (auto const& entry : entries) {
        auto const id = name(entry);
        if (equal(id.substr(id.rfind('.') + 1), appId))
            return &entry;
    }
    return nullptr;
}

}
