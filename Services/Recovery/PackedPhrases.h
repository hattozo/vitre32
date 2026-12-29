// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/Phrases.h>
#include <Pictures.h>

// The translations of what the recovery says. They lie among its pictures, as one more file
// would have to get into each initramfs.
namespace Vitre::Recovery {

inline constexpr char const* PhrasesName = "phrases";
Boot::Picture PackPhrases(Phrases const&);
Phrases UnpackPhrases(Boot::Pictures const&);

// The next letter of UTF-8, and 0xfffd for what is none
char32_t NextLetter(std::string_view text, std::size_t& at);

}
