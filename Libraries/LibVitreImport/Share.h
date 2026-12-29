// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>

namespace Vitre::Import {

// Copies a finished import, such as ~/.local/share/Vitre32/Windows/2000, to
// `target`/2000, where all users and the login screen can read it. This runs as
// root, so it takes nothing but plain files and links within a directory, and
// never reads an ISO. An earlier copy is replaced only after this one has
// worked. Returns the new directory. Throws Error.
std::filesystem::path Share(std::filesystem::path const& import, std::filesystem::path const& target = "/usr/local/share/Vitre32/Windows");

// The texts and fonts of other languages, from ~/.local/share/Vitre32/Languages. Share()
// does that, too. Throws Error.
void ShareLanguages(std::filesystem::path const& languages, std::filesystem::path const& target = "/usr/local/share/Vitre32/Languages");

// Copies those again that `imports`, the ~/.local/share/Vitre32/Windows of a user, has
// from a newer importer than `target`. Returns how many. Throws Error.
int ShareNewer(std::filesystem::path const& imports, std::filesystem::path const& target = "/usr/local/share/Vitre32/Windows");
// False if there is nothing in `shared`
bool IsNewer(std::filesystem::path const& import, std::filesystem::path const& shared);

// Where the login screen and the boot screen have theirs. Only to look at, as tests can
// put it elsewhere (VITRE_TEST_LOGIN_IMPORTS).
std::filesystem::path SharedImports();
// Whether an import has the boot screen of its version, which older ones lack
bool HasBootScreen(std::filesystem::path const& import);

inline constexpr char const* LoginSettings = "/usr/local/share/Vitre32/Login/Vitre32/Settings.ini";

// Gives the login screen the user's layout of screens and keyboard, so that it
// shows on the right screen and takes passwords as typed. Nothing else: like that
// of Windows, it doesn't follow anyone's colors. `target` is what vitre32-login
// uses as its settings. `edition` is used instead of that in the settings, if it
// isn't empty. Throws Error.
//
// What is in [Login] there is for the login screen alone, and stays until it is set
// again: which version it looks like, whether it shows the pearl, and its background.
// `picture` becomes that, copied beside `target`.
void ShareSettings(std::filesystem::path const& settings, std::filesystem::path const& target = LoginSettings, std::string const& edition = {}, std::filesystem::path const& picture = {});

}
