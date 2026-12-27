// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre {

// An INI file. Comments, blank lines and ordering survive a load/save cycle.
// Only whole-line comments ('#' or ';') exist, because values may contain '#'.
class ConfigFile {
public:
    static std::optional<ConfigFile> Load(std::filesystem::path const&);
    static ConfigFile Parse(std::string_view text);

    std::optional<std::string> Get(std::string_view section, std::string_view key) const;
    std::optional<int> GetInt(std::string_view section, std::string_view key) const;
    std::optional<bool> GetBool(std::string_view section, std::string_view key) const;

    // Every section that has a header or an entry, in order.
    std::vector<std::string> Sections() const;
    std::vector<std::string> Keys(std::string_view section) const;
    // Takes an entry out, if there is one.
    void Remove(std::string_view section, std::string_view key);
    void RemoveSection(std::string_view section); // all entries of it

    // Line breaks in the value become spaces, so a value cannot add entries.
    void Set(std::string_view section, std::string_view key, std::string_view value);

    std::string ToString() const;
    // Atomic: readers see either the old file or the new one.
    bool Save(std::filesystem::path const&) const;

private:
    static std::optional<ConfigFile> Read(std::filesystem::path const&);
    enum class Kind { Other, Section, Entry };
    struct Line {
        Kind kind { Kind::Other };
        std::string section;
        std::string key;
        std::string value;
        std::string raw;
    };
    std::vector<Line> m_lines;
    // What policies say for the settings, see Policy.h. It is never written to the file.
    std::shared_ptr<void const> m_policies;
    std::optional<std::string> Forced(std::string_view section, std::string_view key) const;
    bool IsFrozen(std::string_view section, std::string_view key) const;
};

}
