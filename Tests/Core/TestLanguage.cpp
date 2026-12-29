// SPDX-License-Identifier: BSD-2-Clause
#include "../TestHarness.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/NextSession.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace Vitre;
namespace fs = std::filesystem;

// All in one, as a program has one language for as long as it runs
TEST(TranslatesOurTexts)
{
    auto pattern = (fs::temp_directory_path() / "VitreLanguage.XXXXXX").string();
    fs::path const root = ::mkdtemp(pattern.data());
    for (auto const* place : { "config/Vitre32", "data/Vitre32/Languages/ja/Fonts", "res/Languages" })
        fs::create_directories(root / place);
    std::ofstream(root / "config/Vitre32/Settings.ini") << "[Shell]\nLanguage=ja\n";
    std::ofstream(root / "data/Vitre32/Languages/ja/7.txt") << "# comment\n&Open\t開く(&O)\nTwo\\nlines\t二\\n行\nSize\t線の幅\nbroken\nempty\t\n";
    std::ofstream(root / "data/Vitre32/Languages/ja/2000.txt") << "&Open\t開く2000(&O)\n";
    std::ofstream(root / "data/Vitre32/Languages/ja/Fonts/a.ttc") << "x";
    std::ofstream(root / "res/Languages/ja.txt") << "Size\tサイズ\nStart|button\tスタート\n";
    std::ofstream(root / "res/Languages/Fonts.ini") << "[ja]\nFiles=a.ttc, b.ttc\nSegoe UI=Meiryo\nTahoma=MS UI Gothic, 12\n[Linked]\nTahoma=One, Two\n";
    ::setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);
    ::setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    ::setenv("XDG_DATA_DIRS", (root / "nowhere").c_str(), 1);
    ::setenv("VITRE_RES_DIR", (root / "res").c_str(), 1);
    ::setenv("LANG", "de_DE.UTF-8", 1);
    ::unsetenv("LC_ALL");

    CHECK(ImportedLanguages() == std::vector<std::string> { "ja" });
    CHECK(Language() == "ja");
    CHECK(Translated("&Open") == "開く2000(&O)"); // that of the current version comes first
    CHECK(Translated("Two\nlines") == "二\n行");
    CHECK(Translated("Size") == "サイズ"); // ours is better
    CHECK(Translated("Unknown") == "Unknown" && TranslationOf("Unknown").empty() && TranslationOf("broken").empty() && TranslationOf("empty").empty() && Translated("").empty());
    CHECK(FontForLanguage("Segoe UI", 12).family == "Meiryo" && FontForLanguage("Segoe UI", 12).pixels == 12);
    CHECK(FontForLanguage("Tahoma", 11).pixels == 12 && FontForLanguage("Tahoma", 19).pixels == 19 && FontForLanguage("Arial", 11).family == "Arial");
    CHECK(FontFileForLanguage() == root / "data/Vitre32/Languages/ja/Fonts/a.ttc");
    CHECK((LinkedFonts("Tahoma") == std::vector<std::string> { "One", "Two" }) && LinkedFonts("Arial").empty());
    CHECK(LanguageDirectory("../..").empty() && LanguageDirectory("fr").empty());
    for (std::string const text : { "a\tb\nc\\d", "", "\\" })
        CHECK(UnescapedText(EscapedText(text)) == text);
    fs::remove_all(root);
}

TEST(ChangesTheLanguageWithTheNextSession)
{
    auto settings = ConfigFile::Parse("[Shell]\nEdition=7\n");
    NextSession::SetLanguage(settings, "ja");
    CHECK(!settings.Get("Shell", "Language") && NextSession::ChosenLanguage(settings) == "ja");
    NextSession::SetLanguage(settings, "");
    CHECK(!settings.Get("NextSession", "Language") && NextSession::ChosenLanguage(settings).empty());
}

// A translation without its %1 would lose what belongs there.
TEST(OurTranslationsHaveAllPlaces)
{
    auto const placesOf = [](std::string_view text) {
        std::string places;
        for (std::size_t i = 0; i + 1 < text.size(); ++i) {
            if (text[i] == '%' && (text[i + 1] == 'n' || (text[i + 1] >= '1' && text[i + 1] <= '9')) && places.find(text[i + 1]) == std::string::npos)
                places += text[i + 1];
        }
        std::ranges::sort(places);
        return places;
    };
    int count = 0;
    for (auto const& entry : fs::directory_iterator(VITRE_SOURCE_DIR "/Base/Res/Languages")) {
        if (entry.path().extension() != ".txt")
            continue;
        std::ifstream file(entry.path());
        for (std::string line; std::getline(file, line);) {
            if (line.empty() || line[0] == '#')
                continue;
            auto const tab = line.find('\t');
            CHECK(tab != std::string::npos && line.find('\t', tab + 1) == std::string::npos);
            if (placesOf(line.substr(0, tab)) != placesOf(line.substr(tab + 1)))
                std::cerr << line << '\n';
            CHECK(placesOf(line.substr(0, tab)) == placesOf(line.substr(tab + 1)));
            ++count;
        }
    }
    CHECK(count > 2000);
}
