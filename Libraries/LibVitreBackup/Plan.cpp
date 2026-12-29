// SPDX-License-Identifier: BSD-2-Clause
#include "Plan.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace Vitre::Backup {

namespace fs = std::filesystem;

namespace {

struct Mount {
    std::string device;
    fs::path place;
};

// Spaces are \040 there.
std::string Unquoted(std::string const& text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 3 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '3') {
            out += char((text[i + 1] - '0') << 6 | (text[i + 2] - '0') << 3 | (text[i + 3] - '0'));
            i += 3;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::vector<Mount> Mounts()
{
    std::vector<Mount> mounts;
    std::ifstream file("/proc/self/mounts");
    for (std::string line; std::getline(file, line);) {
        std::istringstream words(line);
        std::string device, place;
        words >> device >> place;
        mounts.push_back({ Unquoted(device), Unquoted(place) });
    }
    return mounts;
}

std::string UuidOf(std::string const& device)
{
    std::error_code ec;
    auto const wanted = fs::canonical(device, ec);
    if (ec)
        return {};
    for (fs::directory_iterator it("/dev/disk/by-uuid", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        if (fs::canonical(it->path(), ignored) == wanted)
            return it->path().filename().string();
    }
    return {};
}

}

fs::path Location::Root() const
{
    if (uuid.empty())
        return folder;
    std::error_code ec;
    auto const device = fs::canonical("/dev/disk/by-uuid/" + uuid, ec);
    if (ec)
        return {};
    for (auto const& mount : Mounts()) {
        std::error_code ignored;
        if (mount.device.starts_with('/') && fs::canonical(mount.device, ignored) == device)
            return folder.empty() ? mount.place : mount.place / folder;
    }
    return {};
}

Location Location::Of(fs::path const& path)
{
    std::error_code ec;
    auto whole = fs::canonical(path, ec);
    if (ec)
        whole = path;
    Mount best;
    for (auto const& mount : Mounts()) {
        auto const relative = whole.lexically_relative(mount.place);
        bool const isWithin = !relative.empty() && *relative.begin() != "..";
        if (isWithin && mount.place.native().size() >= best.place.native().size())
            best = mount;
    }
    if (best.device.starts_with('/')) {
        if (auto const uuid = UuidOf(best.device); !uuid.empty()) {
            auto const relative = whole.lexically_relative(best.place);
            return { uuid, relative == "." ? fs::path() : relative, {} };
        }
    }
    return { {}, whole, {} };
}

static constexpr char const* s_days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

std::string Schedule::Calendar() const
{
    char text[40];
    int const at = std::clamp(hour, 0, 23);
    switch (often) {
    case Often::Off:
        return {};
    case Often::Daily:
        std::snprintf(text, sizeof(text), "*-*-* %02d:00:00", at);
        break;
    case Often::Weekly:
        std::snprintf(text, sizeof(text), "%s *-*-* %02d:00:00", s_days[std::clamp(day, 0, 6)], at);
        break;
    case Often::Monthly:
        std::snprintf(text, sizeof(text), "*-*-%02d %02d:00:00", std::clamp(day, 1, 28), at);
        break;
    }
    return text;
}

std::time_t Schedule::Next(std::time_t now) const
{
    if (often == Often::Off)
        return 0;
    for (int i = 0; i < 32; ++i) {
        std::tm at {};
        ::localtime_r(&now, &at);
        at.tm_mday += i;
        at.tm_hour = std::clamp(hour, 0, 23);
        at.tm_min = at.tm_sec = 0;
        at.tm_isdst = -1;
        auto const time = std::mktime(&at);
        bool const fits = often == Often::Daily || (often == Often::Weekly ? at.tm_wday == day : at.tm_mday == std::clamp(day, 1, 28));
        if (time > now && fits)
            return time;
    }
    return 0;
}

fs::path Plan::File() { return XdgPaths::ConfigHome() / "Vitre32/Backup.ini"; }

static constexpr char const* s_section = "Backup";
static constexpr char const* s_often[] = { "Off", "Daily", "Weekly", "Monthly" };

Plan Plan::Load()
{
    Plan plan;
    auto const file = ConfigFile::Load(File());
    if (!file)
        return plan;
    auto const get = [&](char const* key) { return UnescapedText(file->Get(s_section, key).value_or("")); };
    plan.location = { get("Drive"), get("Folder"), get("Name") };
    if (plan.location.uuid.find('/') != std::string::npos)
        plan.location = {};
    for (int i = 1; i < 1000; ++i) {
        auto const item = file->Get(s_section, "Item" + std::to_string(i));
        if (!item)
            break;
        if (fs::path const path = UnescapedText(*item); path.is_absolute())
            plan.items.push_back(path);
    }
    plan.hasImage = file->GetBool(s_section, "SystemImage").value_or(false);
    plan.keepsOneImage = file->GetBool(s_section, "KeepOneImage").value_or(false);
    plan.isPaused = file->GetBool(s_section, "Paused").value_or(false);
    auto const often = std::ranges::find(s_often, get("Schedule"), [](char const* name) { return std::string(name); });
    plan.schedule.often = often == std::end(s_often) ? Schedule::Often::Off : Schedule::Often(often - std::begin(s_often));
    plan.schedule.day = std::clamp(file->GetInt(s_section, "Day").value_or(0), 0, 28);
    plan.schedule.hour = std::clamp(file->GetInt(s_section, "Hour").value_or(19), 0, 23);
    return plan;
}

bool Plan::Save() const
{
    ConfigFile file;
    auto const set = [&](std::string const& key, std::string const& value) { file.Set(s_section, key, EscapedText(value)); };
    if (!location.uuid.empty())
        set("Drive", location.uuid);
    set("Folder", location.folder.string());
    set("Name", location.name);
    for (std::size_t i = 0; i < items.size(); ++i)
        set("Item" + std::to_string(i + 1), items[i].string());
    set("SystemImage", hasImage ? "true" : "false");
    set("KeepOneImage", keepsOneImage ? "true" : "false");
    set("Schedule", s_often[int(schedule.often)]);
    set("Paused", isPaused ? "true" : "false");
    set("Day", std::to_string(schedule.day));
    set("Hour", std::to_string(schedule.hour));
    std::error_code ec;
    fs::create_directories(File().parent_path(), ec);
    return file.Save(File());
}

std::vector<fs::path> Plan::Folders() const
{
    if (!items.empty())
        return items;
    return { XdgPaths::Home() };
}

bool Plan::IsLeftOut(fs::path const& path) const
{
    auto const name = path.filename().string();
    // A backup never becomes a part of itself.
    if (name == "Vitre32 Backup" || name == "Vitre32 Image")
        return true;
    if (std::ranges::find(items, path) != items.end())
        return false; // it was asked for
    auto const relative = path.lexically_relative(XdgPaths::Home()).string();
    // Caches, what was thrown away, and programs, which one can install again
    static constexpr char const* s_folders[] = { ".cache", ".local/share/Trash", ".local/share/Vitre32/Windows", ".local/share/Vitre32/NextImport", ".local/share/Vitre32/OwnWine", ".thumbnails",
        ".local/share/Steam", ".steam", ".local/share/flatpak", ".local/share/containers", ".npm", ".cargo/registry", ".rustup", ".gradle/caches", ".m2/repository", "snap" };
    if (std::ranges::find(s_folders, relative, [](char const* folder) { return std::string(folder); }) != std::end(s_folders))
        return true;
    return name == "Cache" || name == "CacheStorage" || name == "Code Cache" || name == "GPUCache" || name == "node_modules" || name == "__pycache__" || name.starts_with(".Trash-");
}

static fs::path OutcomeFile() { return XdgPaths::StateHome() / "Vitre32/Backup.ini"; }
static constexpr char const* s_results[] = { "None", "Good", "Skipped", "Cancelled", "Failed" };

Outcome Outcome::Load()
{
    Outcome outcome;
    auto const file = ConfigFile::Load(OutcomeFile());
    if (!file)
        return outcome;
    auto const found = std::ranges::find(s_results, file->Get("Last", "Result").value_or(""), [](char const* name) { return std::string(name); });
    if (found != std::end(s_results))
        outcome.result = Result(found - std::begin(s_results));
    outcome.time = std::time_t(std::atoll(file->Get("Last", "Time").value_or("0").c_str()));
    outcome.error = file->Get("Last", "Error").value_or("");
    return outcome;
}

void Outcome::Save() const
{
    ConfigFile file;
    file.Set("Last", "Result", s_results[int(result)]);
    file.Set("Last", "Time", std::to_string(time));
    if (!error.empty())
        file.Set("Last", "Error", error);
    std::error_code ec;
    fs::create_directories(OutcomeFile().parent_path(), ec);
    file.Save(OutcomeFile());
}

}
