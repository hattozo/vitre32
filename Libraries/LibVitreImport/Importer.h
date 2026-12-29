// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <filesystem>
#include <functional>

namespace Vitre::Import {

// The version of Windows on an ISO: 2000, XP, Vista or 7. Empty for anything
// else, and never throws.
std::string Identify(std::filesystem::path const& iso);
// Whether ImportIso() can read that version.
bool IsSupported(std::string_view edition);
// Whether the desktop can look like that version, and not only read its ISO.
bool IsReady(std::string_view edition);

struct Result {
    std::string edition; // 2000, and later XP, Vista and 7
    std::filesystem::path directory;
    std::string language; // of its texts, such as "ja"; empty for English
    std::vector<std::string> problems; // things that this ISO lacks
};

// Takes the artwork out of an ISO of Windows and puts it below `target`, by
// default in Windows/ in Vitre32's data directory. An earlier import of the
// same version is replaced, but only after this one has worked.
//
// `progress` gets what happens now and how much is done, from 0 to 100.
// Throws Error.
Result ImportIso(std::filesystem::path const& iso, std::filesystem::path const& target = {},
    std::function<void(std::string const&, int)> const& progress = {});

// Imports the current edition again if that was done by an older version of this
// program and the ISO is still there. Returns whether it did. Throws Error.
//
// That takes a while, so it happens during a session and only prepares the new one,
// which the next session begins with.
bool Update();
// What an import by this version of the program has as [Import] Format
char const* FormatVersion();
// Puts it into place, at once. Returns whether there was one.
bool UsePrepared();

// Writes all icons, cursors and bitmaps of a program for Windows as PNG files.
// This is how the numbers in Base/Res/Import were found.
void DumpResources(std::filesystem::path const& program, std::filesystem::path const& directory);

}
