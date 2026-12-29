// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortableExecutable.h"

#include <map>

namespace Vitre::Import {

// All texts of a program or library, by their places in it, which are the same in
// each language:
//   S1234     a text of its string table
//   G1234     one of its messages
//   D100.0    the title of a dialog, and D100.1 that of its first control
//   M100.2.1  the first item in the menu of the second one of a menu bar
// Texts that are damaged are left out.
std::map<std::string, std::string> ReadTexts(PortableExecutable const&);

// The same text as our programs write it: with %1 and %2 for what is put into it, and
// without the key at its end ("\tCtrl+C").
std::string ToOurForm(std::string const&);
// The translation of `ours`, for which Windows says `theirs` in another language: with the
// same marks and spaces, or nothing if both can't mean the same.
std::string Fitted(std::string const& ours, std::string const& theirs);
// Without what marks a letter: "&Open", and "開く(&O)" as in Japanese
std::string WithoutMnemonic(std::string const&);

}
