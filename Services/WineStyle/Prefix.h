// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Registry.h"

namespace Vitre::Wine {

// The directory with the programs and the registry of Wine.
class Prefix {
public:
    explicit Prefix(std::filesystem::path path);

    // $WINEPREFIX or ~/.wine, and those in [Wine] Prefixes of the settings
    // file. Only those that exist: Wine would create any other.
    static std::vector<Prefix> All();

    std::filesystem::path const& Path() const { return m_path; }

    // Saves the values from before, unless that was already done, and sets
    // these. Does nothing if they are already set.
    bool Apply(std::vector<RegistryValue> const&);
    // Brings back the values from before the first Apply().
    bool Restore();

private:
    bool Save(std::vector<RegistryValue> const&) const;
    bool Regedit(std::vector<std::string> const& arguments) const;
    std::filesystem::path StateFile(char const* extension) const;

    std::filesystem::path m_path;
};

}
