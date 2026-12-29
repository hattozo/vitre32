// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ConfigFile.h"

#include <string>

// Another version of Windows only takes effect when the user logs on again, as
// programs that are running would otherwise become a mixture of both.
namespace Vitre::NextSession {

// Notes it in the settings, without changing anything else in them. The current
// version means that nothing is to change.
void SetEdition(ConfigFile&, std::string const& edition, std::string const& scheme);
// Makes it the current one at once, and forgets what belongs to the other.
void SwitchEdition(ConfigFile&, std::string const& edition, std::string const& scheme);
// The same for the language of the desktop, such as "ja". Empty for that of the system
void SetLanguage(ConfigFile&, std::string const& language);
// What it is, or will be then
std::string ChosenLanguage(ConfigFile const&);
// Before anything of a session starts.
void Apply();

}
