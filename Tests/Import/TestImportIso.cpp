// SPDX-License-Identifier: BSD-2-Clause
// Imports the real ISOs in $VITRE_TEST_ISO_DIR, and is skipped without it.
#define VITRE_TEST_OWN_MAIN
#include "TestHarness.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreImport/Image.h>
#include <LibVitreImport/Importer.h>
#include <LibVitreImport/SevenZip.h>

#include <algorithm>
#include <cstdlib>

using namespace Vitre::Import;
namespace fs = std::filesystem;

static void CheckImport(Result const& result)
{
    for (auto const& problem : result.problems)
        std::cerr << result.edition << ": " << problem << '\n';
    CHECK(result.problems.empty());
    auto const& root = result.directory;
    for (auto const& entry : fs::recursive_directory_iterator(root)) {
        CHECK(fs::exists(entry.path())); // no broken links
        if (entry.is_regular_file())
            CHECK(entry.file_size() > 0);
    }
    for (auto const* icon : { "folder", "computer", "user-trash", "text-x-generic", "system-shutdown" }) {
        auto const image = ReadPng(ReadFile(root / "Icons" / ("Vitre32-" + result.edition) / "32x32" / (std::string(icon) + ".png")));
        CHECK(image.width == 32 && image.height == 32);
        CHECK(std::any_of(image.pixels.begin(), image.pixels.end(), [](auto p) { return p >> 24 == 0; }));
        CHECK(std::any_of(image.pixels.begin(), image.pixels.end(), [](auto p) { return p >> 24 == 255; }));
    }
    if (result.edition == "2000") {
        auto const scheme = Vitre::ConfigFile::Load(root / "Schemes/Windows Standard.ini");
        CHECK(scheme && scheme->Get("Colors", "ActiveTitle") == "#0a246a");
        CHECK(scheme && scheme->GetInt("Metrics", "CaptionHeight") == 18);
        CHECK(fs::exists(root / "Schemes/Brick.ini"));
        auto const sounds = Vitre::ConfigFile::Load(root / "SoundSchemes/Windows Default.ini");
        CHECK(sounds && sounds->Get("Sounds", "SystemStart") == "Windows Logon Sound.wav");
        CHECK(sounds && sounds->Get("Sounds", "SystemDefault") == "ding.wav");
        for (auto const* event : { "SystemStart", "SystemExit", "Navigating", "SystemDefault", "SystemHand", "EmptyRecycleBin" })
            CHECK(sounds && fs::exists(root / "Sounds" / sounds->Get("Sounds", event).value_or("missing")));
        CHECK(fs::exists(root / "Fonts/microssbd.ttf"));
        auto const utopia = Vitre::ConfigFile::Load(root / "SoundSchemes/Utopia Sound Scheme.ini");
        CHECK(utopia && fs::exists(root / "Sounds" / utopia->Get("Sounds", "Minimize").value_or("missing")));
    }
    if (result.edition == "Vista") {
        auto const folder = ReadPng(ReadFile(root / "Icons/Vitre32-Vista/256x256/folder.png"));
        CHECK(folder.width == 256 && folder.height == 256);
        auto const aero = Vitre::ConfigFile::Load(root / "Schemes/Windows Aero.ini");
        CHECK(aero && aero->Get("Colors", "ButtonFace") == "#f0f0f0" && aero->Get("Fonts", "Caption") == "Segoe UI,-12,400,0");
        CHECK(aero && aero->GetInt("Metrics", "PaddedBorderWidth") == 4 && aero->Get("Style", "GlassColor") == "#45409efe");
        CHECK(fs::exists(root / "Schemes/Windows Vista Basic.ini") && fs::exists(root / "Schemes/Windows Standard.ini"));
        auto const style = Vitre::ConfigFile::Load(root / "Styles/aero-normalcolor/Style.ini");
        CHECK(style && style->Get("dwmwindow", "diskstream") && style->Get("dwmwindow.topframe", "atlasrect") == "15, 692, 36, 746");
        CHECK(style && style->Get("explorer::listview", "inherits") == "listview" && style->Get("button.pushbutton", "bgtype") == "imagefile");
        auto const sounds = Vitre::ConfigFile::Load(root / "SoundSchemes/Windows Default.ini");
        for (auto const* event : { "SystemExit", "WindowsLogon", "WindowsLogoff", "Navigating", "SystemDefault", "SystemHand", "EmptyRecycleBin", "WindowsUAC" })
            CHECK(sounds && fs::exists(root / "Sounds" / sounds->Get("Sounds", event).value_or("missing")));
        CHECK(fs::file_size(root / "StartSound.wav") > 500000); // the one that is hidden in a library
        for (auto const* film : { "Copy", "Move", "Recycle", "Delete" })
            CHECK(fs::file_size(root / "Bitmaps/Films" / (std::string(film) + ".ftr")) > 50000);
        for (auto const* file : { "Bitmaps/Orb4.png", "Bitmaps/Logon1920x1200.jpg", "Wallpapers/img24.jpg", "Fonts/segoeui.ttf", "UserPictures/user.png" })
            CHECK(fs::exists(root / file));
    }
    if (result.edition == "7") {
        // Names of a line of Vista whose others are new here
        for (auto const* icon : { "category-appearance", "category-performance", "image-viewer", "autoplay", "event-viewer" })
            CHECK(fs::exists(root / "Icons/Vitre32-7/32x32" / (std::string(icon) + ".png")));
        // The one that everybody knows is in a library, and only a short one is an event.
        CHECK(fs::file_size(root / "StartSound.wav") > 500000);
        auto const sounds = Vitre::ConfigFile::Load(root / "SoundSchemes/Windows Default.ini");
        CHECK(sounds && sounds->Get("Sounds", "SystemStart") == "Windows Startup.wav");
        CHECK(fs::file_size(root / "Sounds/Windows Startup.wav") < 500000);
        for (auto const* file : { "CountryThemes.ini", "Pointers/Pointers.ini", "Pointers/brush.png", "Bitmaps/NowPlaying/PanelWide.png", "Bitmaps/LogoOrb.png", "Wallpapers/img0.jpg", "Fonts/segoeui.ttf" })
            CHECK(fs::exists(root / file));
    }
}

int main()
{
    auto const* directory = std::getenv("VITRE_TEST_ISO_DIR");
    if (!directory)
        return 77;
    TemporaryDirectory const target(fs::temp_directory_path());
    int imported = 0;
    for (auto const& entry : fs::directory_iterator(directory)) {
        try {
            CheckImport(ImportIso(entry.path(), target.Path()));
            ++imported;
        } catch (Error const& error) {
            std::cout << entry.path().filename() << ": " << error.what() << '\n';
        }
    }
    CHECK(imported > 0);
    return Vitre::Test::failures ? 1 : 0;
}
