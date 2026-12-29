// SPDX-License-Identifier: BSD-2-Clause
#include "Store.h"

#include <LibVitreCore/Language.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <pwd.h>
#include <unistd.h>

namespace Vitre::Backup {

namespace fs = std::filesystem;

static constexpr char const* s_folder = "Vitre32 Backup";
static constexpr std::string_view s_set = "Backup Set ";

std::string Store::ThisOwner()
{
    char host[256] = "computer";
    ::gethostname(host, sizeof(host) - 1);
    auto const* user = ::getpwuid(::getuid());
    auto name = std::string(host) + '-' + (user && user->pw_name ? user->pw_name : "user");
    std::ranges::replace_if(name, [](char c) { return !std::isalnum(std::uint8_t(c)) && c != '-' && c != '_' && c != '.'; }, '_');
    return name;
}

std::time_t Store::TimeOf(std::string const& name)
{
    std::tm at {};
    char end = 0;
    if (name.size() != 17 || std::sscanf(name.c_str(), "%4d-%2d-%2d %2d%2d%2d%c", &at.tm_year, &at.tm_mon, &at.tm_mday, &at.tm_hour, &at.tm_min, &at.tm_sec, &end) != 6)
        return 0;
    at.tm_year -= 1900;
    at.tm_mon -= 1;
    at.tm_isdst = -1;
    auto const time = std::mktime(&at);
    return time < 0 ? 0 : time;
}

std::string Store::NameOf(std::time_t time)
{
    std::tm at {};
    ::localtime_r(&time, &at);
    char text[40];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H%M%S", &at);
    return text;
}

std::vector<std::string> Store::Owners(fs::path const& root)
{
    std::vector<std::string> owners;
    std::error_code ec;
    for (fs::directory_iterator it(root / s_folder, ec), end; !ec && it != end; it.increment(ec)) {
        auto const name = it->path().filename().string();
        if (!Store(root, name).Backups().empty())
            owners.push_back(name);
    }
    std::ranges::sort(owners);
    return owners;
}

Store::Store(fs::path root, std::string const& owner)
    : m_directory(root / s_folder / owner)
{
    if (root.empty() || owner.empty() || owner[0] == '.' || owner.find('/') != std::string::npos)
        return;
    std::error_code ec;
    for (fs::directory_iterator it(m_directory, ec), end; !ec && it != end; it.increment(ec)) {
        auto const set = it->path().filename().string();
        if (!set.starts_with(s_set) || !TimeOf(set.substr(s_set.size())))
            continue;
        std::error_code ignored;
        for (fs::directory_iterator one(it->path(), ignored), last; !ignored && one != last; one.increment(ignored)) {
            if (one->path().extension() == ".catalog" && TimeOf(one->path().stem().string()))
                m_backups.push_back({ set, one->path().stem().string() });
        }
    }
    std::ranges::sort(m_backups, {}, [](One const& one) { return std::pair(one.set, one.name); });
}

// KIND SIZE MODIFIED VOLUME PATH, or "x PATH" for one that is gone
void Store::ReadCatalog(int backup, Files& files, std::set<std::string>* gone) const
{
    std::ifstream file(m_backups[std::size_t(backup)].Catalog(m_directory));
    for (std::string line; std::getline(file, line);) {
        if (line.size() < 3 || line[1] != '\t')
            continue;
        if (line[0] == 'x') {
            if (gone)
                files.erase(UnescapedText(line.substr(2)));
            continue;
        }
        Version version { Version::Kind(line[0]), 0, 0, backup, 0 };
        if (line[0] != 'f' && line[0] != 'd' && line[0] != 'l')
            continue;
        char* at = line.data() + 2;
        version.size = std::strtoull(at, &at, 10);
        version.modified = std::strtoll(at, &at, 10);
        version.volume = int(std::strtol(at, &at, 10));
        if (*at != '\t')
            continue;
        auto path = UnescapedText(at + 1);
        // Nothing that would lead elsewhere when it is restored
        if (path.empty() || path[0] == '/' || ("/" + path + "/").find("/../") != std::string::npos || path.find('\0') != std::string::npos)
            continue;
        files.insert_or_assign(std::move(path), version);
    }
}

Store::Files Store::Read(int upTo) const
{
    Files files;
    for (int i = 0; i < int(m_backups.size()) && (upTo < 0 || i <= upTo); ++i)
        ReadCatalog(i, files, nullptr);
    return files;
}

Store::Files Store::Current() const
{
    Files files;
    std::set<std::string> gone;
    for (int i = 0; i < int(m_backups.size()); ++i) {
        if (m_backups[std::size_t(i)].set == m_backups.back().set)
            ReadCatalog(i, files, &gone);
    }
    return files;
}

std::vector<Store::Set> Store::Sets() const
{
    std::vector<Set> sets;
    for (auto const& one : m_backups) {
        if (sets.empty() || sets.back().name != one.set) {
            sets.push_back({ one.set, TimeOf(one.name), 0, 0 });
            std::error_code ec;
            for (fs::directory_iterator it(m_directory / one.set, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code ignored;
                if (auto const size = it->file_size(ignored); !ignored)
                    sets.back().bytes += size;
            }
        }
        sets.back().last = TimeOf(one.name);
    }
    return sets;
}

bool Store::Remove(std::string const& set)
{
    if (std::ranges::find(m_backups, set, &One::set) == m_backups.end())
        return false;
    std::error_code ec;
    fs::remove_all(m_directory / set, ec);
    std::erase_if(m_backups, [&](One const& one) { return one.set == set; });
    return !ec;
}

std::vector<fs::path> Store::Parts(One const& one, int volume) const
{
    std::vector<fs::path> parts;
    for (int i = 0; i < 1000; ++i) {
        char end[16];
        std::snprintf(end, sizeof(end), ".%03d", i);
        auto path = m_directory / one.set / (one.name + '-' + std::to_string(volume) + ".tar.zst" + end);
        std::error_code ec;
        if (!fs::is_regular_file(path, ec))
            break;
        parts.push_back(std::move(path));
    }
    return parts;
}

}
