// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ConfigFile.h"

#include <string>
#include <vector>

namespace Vitre {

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
    std::vector<std::string> mimeTypes;
    bool terminal { false };
    bool isOfOtherVersion { false }; // of Windows than the current one
    bool hidden { false }; // not for menus, but it may still name a window

    // What else it can do, such as opening a new window: a name and a command
    struct Action {
        std::string name;
        std::vector<std::string> command;
    };
    std::vector<Action> Actions() const;

    // Empty if it isn't a program, or not one for this desktop.
    static std::optional<DesktopEntry> FromConfig(ConfigFile const&, std::string id, std::string const& locale);

    bool HasCategory(std::string_view) const;
    // Whether it changes settings that matter here. Those of other desktops and
    // package managers only claim to.
    bool IsInControlPanel() const;
    // The command line, with the given files if the program takes any. Empty if
    // Exec is malformed.
    std::vector<std::string> Command(std::vector<std::string> const& files = {}) const;
};

// All programs, sorted by name. An entry in the user's directory replaces the
// system's one with the same id.
std::vector<DesktopEntry> LoadDesktopEntries();
// What starts together with the desktop: ~/.config/autostart, and those of the
// system that the user has not turned off there. Without those that are only for
// other desktops.
std::vector<DesktopEntry> LoadAutostart();
std::vector<std::filesystem::path> ApplicationDirs();
// The program that a window belongs to, by its app id or X11 class. May be null.
DesktopEntry const* FindEntryForWindow(std::vector<DesktopEntry> const&, std::string_view appId);

}
