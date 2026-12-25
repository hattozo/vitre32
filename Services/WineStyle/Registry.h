// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Vitre::Wine {

// Values as in a .reg file, such as "Text" or hex:01,02. Empty for one that
// does not exist.
struct RegistryValue {
    std::string key;
    std::string name;
    std::string data;
    bool operator==(RegistryValue const&) const = default;
};

// What makes programs look like a color scheme. It always lists the same
// values, so those from before can be saved.
std::vector<RegistryValue> ValuesFor(Theme const&, std::filesystem::path const& fonts, bool smoothFonts = false);
// The same for a visual style of Windows XP, which Wine can draw itself. Goes after
// the others. Nothing if this scheme has none.
std::vector<RegistryValue> StyleValues(std::filesystem::path const& scheme);

// The icons of folders, drives and the like, from the original programs in this
// directory. Nothing if they are not there. Wine only looks for them in the part
// of the registry that is for all users of the prefix.
std::vector<RegistryValue> IconValues(std::filesystem::path const& directory);
// The sounds of Windows' events. Those without a file are silent.
std::vector<RegistryValue> SoundValues(std::function<std::filesystem::path(std::string const& event)> const& find);

// Reads what `regedit /E` writes: by key and name, both in lower case. The name
// of a key's own value is empty.
std::map<std::pair<std::string, std::string>, std::string> ParseExport(std::string_view);

// A .reg file that sets these values, and removes the empty ones. As UTF-8,
// which Wine does not read: see ToUtf16().
std::string ToRegFile(std::vector<RegistryValue> const&);

// Between UTF-8 and little-endian UTF-16 with a byte order mark, as in .reg files.
std::string ToUtf16(std::string_view);
std::string FromUtf16(std::string_view);

}
