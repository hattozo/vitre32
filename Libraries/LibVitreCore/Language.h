// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre {

// The language of the desktop itself, such as "ja" or "zh_TW": [Shell] Language, or else that
// of the environment. Empty for English, which our programs are written in, and if there are
// no texts for the one that was asked for.
//
// Most translations are those of Windows. An ISO in another language brings them, and
// ImportWindows puts them into Vitre32/Languages/<language>/<version>.txt in the directory of
// the user's data. What Windows doesn't have is in Base/Res/Languages/<language>.txt.
std::string const& Language();
// Those that an ISO was imported for
std::vector<std::string> ImportedLanguages();
// Vitre32/Languages/<language> of the user, or else that for all users. Empty without one
std::filesystem::path LanguageDirectory(std::string const& language);

// The text in that language, or as it is if there is no translation
std::string Translated(std::string_view english);
// The same, but empty if there is none
std::string TranslationOf(std::string_view english);

// Windows shows other languages with other letters: the family and the size in pixels that
// stand for "Segoe UI" or "Tahoma" there.
struct FontOfLanguage {
    std::string family;
    int pixels;
};
// Those that are asked for a letter that this one lacks
std::vector<std::string> LinkedFonts(std::string const& family);
FontOfLanguage FontForLanguage(std::string const& family, int pixels);

// The font that has the letters of the language, for programs that draw with a file. Empty
// if any will do.
std::filesystem::path FontFileForLanguage();

// A file with translations: "English<Tab>translation" in each line, with \n, \t and \\.
std::string EscapedText(std::string_view);
std::string UnescapedText(std::string_view);

}
