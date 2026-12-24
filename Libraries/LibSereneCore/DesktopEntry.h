// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ConfigFile.h"

#include <string>
#include <vector>

namespace Serene {

// An installed program, from a freedesktop.org .desktop file.
struct DesktopEntry {
    std::string id; // such as "org.example.Editor.desktop"
    std::filesystem::path path;
    std::string name; // translated
    std::string comment;
    std::string exec;
    std::string icon; // a name or an absolute path
    std::string workingDirectory;
    std::string windowClass;
    std::vector<std::string> categories;
    bool terminal { false };
    bool hidden { false }; // not for menus, but it may still name a window

    // Empty if it isn't a program, or not one for this desktop.
    static std::optional<DesktopEntry> FromConfig(ConfigFile const&, std::string id, std::string const& locale);

    bool HasCategory(std::string_view) const;
    // The command line without a file to open. Empty if Exec is malformed.
    std::vector<std::string> Command() const;
};

// All programs, sorted by name. An entry in the user's directory replaces the
// system's one with the same id.
std::vector<DesktopEntry> LoadDesktopEntries();
std::vector<std::filesystem::path> ApplicationDirs();

}
