// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <map>
#include <optional>
#include <string_view>

namespace Vitre::Import {

// The registry entries in a setup file, such as HIVEDEF.INF.
class SetupInf {
public:
    struct Value {
        std::string key;  // without the root, such as HKCU
        std::string name; // empty for the default value
        std::string text;
        std::vector<std::uint8_t> binary;
    };

    SetupInf() = default;
    explicit SetupInf(std::vector<Value> values)
        : m_values(std::move(values))
    {
    }
    static SetupInf Parse(Bytes);

    std::vector<Value> const& Values() const { return m_values; }
    // Upper and lower case are the same.
    std::optional<std::string> Text(std::string_view key, std::string_view name) const;
    // Of any section, as setup files for the text mode have no registry entries.
    std::optional<std::string> Entry(std::string_view name) const;

private:
    std::vector<Value> m_values;
    std::map<std::string, std::string> m_entries; // by the name in lower case
};

bool EqualsIgnoringCase(std::string_view, std::string_view);
std::string ToLower(std::string_view);

}
