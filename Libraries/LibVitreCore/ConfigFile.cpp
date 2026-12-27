// SPDX-License-Identifier: BSD-2-Clause
#include "ConfigFile.h"

#include "Policy.h"
#include "XdgPaths.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

static std::string_view Trim(std::string_view s)
{
    auto const first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

// Only for the settings of the user. Nothing if there are no policies.
static std::shared_ptr<void const> PoliciesFor(std::filesystem::path const& path)
{
    // To know them, the version of Windows is needed, which is in the settings.
    if (Policy::IsBusy() || path != XdgPaths::SettingsFile())
        return {};
    auto overlay = Policy::Now();
    if (overlay.forced.empty() && overlay.frozen.empty())
        return {};
    return std::make_shared<Policy::Overlay const>(std::move(overlay));
}

std::optional<ConfigFile> ConfigFile::Load(std::filesystem::path const& path)
{
    auto file = Read(path);
    if (auto policies = PoliciesFor(path)) {
        if (!file)
            file.emplace();
        file->m_policies = std::move(policies);
    }
    return file;
}

std::optional<ConfigFile> ConfigFile::Read(std::filesystem::path const& path)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
        return {};
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return {};
    std::string const text { std::istreambuf_iterator<char>(in), {} };
    if (in.bad())
        return {};
    return Parse(text);
}

ConfigFile ConfigFile::Parse(std::string_view text)
{
    ConfigFile file;
    std::string section;
    while (!text.empty()) {
        auto const end = text.find('\n');
        Line line;
        line.raw = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view {} : text.substr(end + 1);

        auto const s = Trim(line.raw);
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            section = Trim(s.substr(1, s.size() - 2));
            line.kind = Kind::Section;
        } else if (!s.empty() && s.front() != '#' && s.front() != ';') {
            if (auto const eq = s.find('='); eq != std::string_view::npos) {
                line.kind = Kind::Entry;
                line.key = Trim(s.substr(0, eq));
                line.value = Trim(s.substr(eq + 1));
            }
        }
        line.section = section;
        file.m_lines.push_back(std::move(line));
    }
    return file;
}

std::optional<std::string> ConfigFile::Forced(std::string_view section, std::string_view key) const
{
    if (m_policies) {
        for (auto const& each : static_cast<Policy::Overlay const*>(m_policies.get())->forced) {
            if (each.section == section && each.key == key)
                return each.value;
        }
    }
    return {};
}

bool ConfigFile::IsFrozen(std::string_view section, std::string_view key) const
{
    if (!m_policies)
        return false;
    auto const& frozen = static_cast<Policy::Overlay const*>(m_policies.get())->frozen;
    return Forced(section, key) || std::any_of(frozen.begin(), frozen.end(), [&](auto const& each) { return each.first == section && (each.second.empty() || each.second == key); });
}

std::optional<std::string> ConfigFile::Get(std::string_view section, std::string_view key) const
{
    if (auto forced = Forced(section, key))
        return forced;
    // The last duplicate wins.
    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it) {
        if (it->kind == Kind::Entry && it->section == section && it->key == key)
            return it->value;
    }
    return {};
}

std::optional<int> ConfigFile::GetInt(std::string_view section, std::string_view key) const
{
    auto const value = Get(section, key);
    if (!value)
        return {};
    int result = 0;
    auto const* end = value->data() + value->size();
    auto const [ptr, ec] = std::from_chars(value->data(), end, result);
    if (ec != std::errc {} || ptr != end)
        return {};
    return result;
}

std::optional<bool> ConfigFile::GetBool(std::string_view section, std::string_view key) const
{
    auto const value = Get(section, key);
    if (value == "true" || value == "1")
        return true;
    if (value == "false" || value == "0")
        return false;
    return {};
}

std::vector<std::string> ConfigFile::Sections() const
{
    std::vector<std::string> sections;
    for (auto const& line : m_lines) {
        if (line.kind != Kind::Other && std::find(sections.begin(), sections.end(), line.section) == sections.end())
            sections.push_back(line.section);
    }
    return sections;
}

std::vector<std::string> ConfigFile::Keys(std::string_view section) const
{
    std::vector<std::string> keys;
    for (auto const& line : m_lines) {
        if (line.kind == Kind::Entry && line.section == section)
            keys.push_back(line.key);
    }
    return keys;
}

void ConfigFile::Remove(std::string_view section, std::string_view key)
{
    if (IsFrozen(section, key))
        return;
    std::erase_if(m_lines, [&](auto const& line) { return line.kind == Kind::Entry && line.section == section && line.key == key; });
}

void ConfigFile::RemoveSection(std::string_view section)
{
    std::erase_if(m_lines, [&](auto const& line) { return line.kind == Kind::Entry && line.section == section; });
}

void ConfigFile::Set(std::string_view section, std::string_view key, std::string_view value)
{
    if (IsFrozen(section, key))
        return;
    std::string clean(value);
    std::replace_if(clean.begin(), clean.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');

    Line entry { Kind::Entry, std::string(section), std::string(key), std::string(Trim(clean)), {} };
    entry.raw = entry.key + '=' + entry.value;

    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it) {
        if (it->kind == Kind::Entry && it->section == section && it->key == key) {
            if (it->value != entry.value)
                *it = std::move(entry);
            return;
        }
    }

    // A new key goes after the section's last entry, before any trailing blanks.
    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it) {
        if (it->kind != Kind::Other && it->section == section) {
            m_lines.insert(it.base(), std::move(entry));
            return;
        }
    }

    if (section.empty()) {
        m_lines.insert(m_lines.begin(), std::move(entry));
        return;
    }
    if (!m_lines.empty())
        m_lines.push_back({ Kind::Other, m_lines.back().section, {}, {}, {} });
    m_lines.push_back({ Kind::Section, entry.section, {}, {}, '[' + entry.section + ']' });
    m_lines.push_back(std::move(entry));
}

std::string ConfigFile::ToString() const
{
    std::string out;
    for (auto const& line : m_lines) {
        out += line.raw;
        out += '\n';
    }
    return out;
}

bool ConfigFile::Save(std::filesystem::path const& path) const
{
    std::error_code ec;
    // Write through a symlink instead of replacing it: dotfile managers use them.
    auto target = std::filesystem::weakly_canonical(path, ec);
    if (ec)
        target = path;
    if (target.has_parent_path())
        std::filesystem::create_directories(target.parent_path(), ec);

    struct stat st {};
    mode_t const mode = ::stat(target.c_str(), &st) == 0 ? (st.st_mode & 0777) : 0644;

    std::string temp = target.string() + ".XXXXXX";
    int const fd = ::mkstemp(temp.data());
    if (fd < 0)
        return false;

    auto const text = ToString();
    std::size_t done = 0;
    while (done < text.size()) {
        auto const n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        done += static_cast<std::size_t>(n);
    }
    bool ok = done == text.size() && ::fchmod(fd, mode) == 0 && ::fsync(fd) == 0;
    ok = ::close(fd) == 0 && ok;
    ok = ok && std::rename(temp.c_str(), target.c_str()) == 0;
    if (!ok)
        ::unlink(temp.c_str());
    return ok;
}

}
