// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <Prefix.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <unistd.h>

using namespace Vitre;
namespace fs = std::filesystem;

static std::string Read(fs::path const& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

TEST(WritesColorsSizesAndFonts)
{
    auto const values = Wine::ValuesFor(Theme(), "/fonts \"x\"");
    auto const has = [&](char const* name, std::string const& data) {
        return std::any_of(values.begin(), values.end(), [&](auto const& value) { return value.name == name && value.data == data; });
    };
    CHECK(has("ActiveTitle", "\"10 36 106\""));
    CHECK(has("CaptionHeight", "\"-270\"")); // as in Windows' own setup file
    CHECK(has("BorderWidth", "\"-15\""));
    CHECK(has("ThemeActive", "\"0\""));
    CHECK(has("Path", "\"/fonts \\\"x\\\"\""));
    auto const caption = std::find_if(values.begin(), values.end(), [](auto const& value) { return value.name == "CaptionFont"; });
    CHECK(caption != values.end() && caption->data.starts_with("hex:f5,ff,ff,ff,00,"));
    CHECK(std::count(caption->data.begin(), caption->data.end(), ',') == 91); // 92 bytes
}

TEST(ReadsWhatItWrites)
{
    auto const smoothing = [](bool smooth) {
        for (auto const& value : Wine::ValuesFor(Theme(), "/fonts", smooth)) {
            if (value.name == "FontSmoothing")
                return value.data;
        }
        return std::string();
    };
    CHECK(smoothing(false) == "\"0\"" && smoothing(true) == "\"2\"");
    auto const values = Wine::ValuesFor(Theme(), "/fonts");
    auto const parsed = Wine::ParseExport(Wine::ToRegFile(values));
    CHECK(parsed.size() == values.size());
    CHECK(parsed.at({ "hkey_current_user\\control panel\\colors", "activetitle" }) == "\"10 36 106\"");
    std::string const letters = "a\u00e9\u20ac\U0001f600";
    CHECK(Wine::FromUtf16(Wine::ToUtf16(letters)) == letters);
    CHECK(Wine::ToUtf16("\u20ac") == std::string("\xff\xfe\xac\x20"));
    auto const wrapped = Wine::ParseExport("REGEDIT4\r\n\r\n[A\\B]\r\n\"Font\"=hex:01,\\\r\n  02,03\r\n\"T\\\\x\"=\"a\\\\b\"\r\n@=\"default\"\r\n");
    CHECK(wrapped.size() == 3 && wrapped.contains({ "a\\b", "" }));
    CHECK(wrapped.at({ "a\\b", "font" }) == "hex:01,02,03");
    CHECK(wrapped.at({ "a\\b", "t\\x" }) == "\"a\\\\b\"");
}

TEST(EventsWithoutASoundAreSilent)
{
    auto const sounds = Wine::SoundValues([](std::string const& event) { return event == "SystemHand" ? fs::path("/a b/chord.wav") : fs::path(); });
    int heard = 0;
    for (auto const& sound : sounds) {
        CHECK(sound.data == "\"\"" || sound.data == "\"\\\\\\\\?\\\\unix/a b/chord.wav\"");
        heard += sound.data != "\"\"";
    }
    CHECK(heard == 1);
}

TEST(GivesWineAVisualStyle)
{
    char name[] = "/tmp/Vitre32WineTestXXXXXX";
    fs::path const root = ::mkdtemp(name);
    fs::create_directories(root / "Vitre32/Styles");
    auto const scheme = root / "Scheme.ini";
    std::ofstream(scheme) << "[Style]\nFile=own.msstyles\nColorName=Blue\nSizeName=NormalSize\n";
    ::setenv("XDG_DATA_HOME", root.c_str(), 1);
    CHECK(Wine::StyleValues(scheme).empty()); // the file is missing
    std::ofstream(root / "Vitre32/Styles/own.msstyles") << "x";
    auto const values = Wine::StyleValues(scheme);
    CHECK(values.size() == 5 && values[0].name == "ThemeActive" && values[0].data == "\"1\"");
    std::ofstream(scheme) << "[Style]\nFile=../own.msstyles\n";
    CHECK(Wine::StyleValues(scheme).empty());
    ::unsetenv("XDG_DATA_HOME");
    fs::remove_all(root);
}

// With a program that stands in for Wine and only notes what it is given.
TEST(SavesOnceAndRestores)
{
    char name[] = "/tmp/Vitre32WineTestXXXXXX";
    fs::path const root = ::mkdtemp(name);
    fs::create_directories(root / "bin");
    fs::create_directories(root / "prefix");
    std::ofstream(root / "prefix/system.reg") << "WINE REGISTRY\n";
    std::ofstream(root / "bin/wine") << R"(#!/bin/sh
echo "$@" >> "$TEST_ROOT/calls"
[ "$2" = /E ] || { [ ! -e "$TEST_ROOT/broken" ]; exit; }
file=${3#*unix}
case $4 in *Colors) printf 'REGEDIT4\r\n\r\n[%s]\r\n"ActiveTitle"="1 2 3"\r\n' "$4" > "$file" ;; esac
)";
    fs::permissions(root / "bin/wine", fs::perms::owner_all);
    ::setenv("TEST_ROOT", root.c_str(), 1);
    ::setenv("PATH", ((root / "bin").string() + ":" + std::getenv("PATH")).c_str(), 1);
    ::setenv("HOME", root.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);

    ::setenv("WINEPREFIX", (root / "missing").c_str(), 1);
    CHECK(Wine::Prefix::All().empty()); // and Wine must not create it
    ::setenv("WINEPREFIX", (root / "prefix").c_str(), 1);
    auto prefixes = Wine::Prefix::All();
    CHECK(prefixes.size() == 1);
    auto& prefix = prefixes.at(0);

    auto const values = Wine::ValuesFor(Theme(), {});
    CHECK(prefix.Apply(values));
    fs::path before;
    for (auto const& entry : fs::directory_iterator(root / "data/Vitre32/Wine")) {
        if (entry.path().string().ends_with(".before.reg"))
            before = entry.path();
    }
    auto const saved = Read(before);
    CHECK(saved.starts_with("\xff\xfeW"));
    CHECK(Wine::FromUtf16(saved).find("\"ActiveTitle\"=\"1 2 3\"") != std::string::npos);
    CHECK(Wine::FromUtf16(saved).find("\"ThemeActive\"=-") != std::string::npos); // there was none
    auto const calls = Read(root / "calls");
    CHECK(prefix.Apply(values)); // nothing new
    CHECK(Read(root / "calls") == calls);

    // Another scheme must not replace the saved values with ours.
    Theme other;
    other.Set(ColorRole::ActiveTitle, Color::FromRgb(0x123456));
    CHECK(prefix.Apply(Wine::ValuesFor(other, {})));
    CHECK(Read(before) == saved);

    // What a newer version sets in addition is saved, too, and the rest stays.
    fs::create_directories(root / "icons");
    std::ofstream(root / "icons/shell32.dll") << "MZ";
    auto const icons = Wine::IconValues(root / "icons");
    CHECK(icons.size() > 5 && icons.at(0).name.empty() && icons.at(0).data.ends_with("shell32.dll,-4\""));
    CHECK(Wine::IconValues(root / "nowhere").empty());
    auto more = values;
    more.insert(more.end(), icons.begin(), icons.end());
    CHECK(prefix.Apply(more));
    auto const both = Wine::FromUtf16(Read(before));
    CHECK(both.starts_with(Wine::FromUtf16(saved)));
    CHECK(both.find("Folder\\DefaultIcon]\r\n@=-") != std::string::npos);
    CHECK(both.find("Windows Registry", 10) == std::string::npos);
    auto const again = Wine::ParseExport(both);
    CHECK(again.at({ "hkey_local_machine\\software\\classes\\folder\\defaulticon", "" }) == "-");

    std::ofstream(root / "broken") << "";
    CHECK(!prefix.Restore());
    CHECK(fs::exists(before)); // for another try
    fs::remove(root / "broken");
    CHECK(prefix.Restore());
    CHECK(!fs::exists(before));
    fs::remove_all(root);
}
