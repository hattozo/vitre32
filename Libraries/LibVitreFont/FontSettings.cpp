// SPDX-License-Identifier: BSD-2-Clause
#include "FontSettings.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fontconfig/fontconfig.h>
#include <fstream>

namespace Vitre {

static FontSettings LoadInEnglish(Theme const& theme)
{
    FontSettings fonts;
    fonts.system = theme[FontRole::Message];
    fonts.title = theme[FontRole::Caption];
    fonts.menu = theme[FontRole::Menu];
    fonts.fixed = { "Lucida Console", 12, false, false };
    // Other fonts look bad without it.
    fonts.antialias = !XdgPaths::FindResource("Fonts/tahoma.ttf");
    // Vista is the first version that smooths letters by default (ClearType).
    fonts.subpixels = XdgPaths::IsSince("Vista");
    fonts.antialias = fonts.antialias || fonts.subpixels;
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile());
    if (!file)
        return fonts;
    auto const apply = [&](ThemeFont& font, char const* family, char const* size) {
        font.family = file->Get("Fonts", family).value_or(font.family);
        if (auto const points = file->GetInt("Fonts", size))
            font.pixels = int(std::lround(std::clamp(*points, 4, 72) * 96 / 72.0));
    };
    apply(fonts.system, "Family", "Size");
    apply(fonts.menu, "Family", "Size");
    apply(fonts.title, "Family", "Size");
    apply(fonts.title, "TitleFamily", "TitleSize");
    apply(fonts.fixed, "FixedFamily", "FixedSize");
    fonts.antialias = file->GetBool("Fonts", "Antialias").value_or(fonts.antialias);
    fonts.subpixels = fonts.subpixels && fonts.antialias;
    return fonts;
}

FontSettings FontSettings::Load(Theme const& theme)
{
    auto fonts = LoadInEnglish(theme);
    for (auto* font : { &fonts.system, &fonts.title, &fonts.menu, &fonts.fixed }) {
        auto other = FontForLanguage(font->family, font->pixels);
        font->family = std::move(other.family);
        font->pixels = other.pixels;
    }
    return fonts;
}

// Those that the letters of another language need, from its ISO
static std::filesystem::path LanguageFonts()
{
    std::error_code ec;
    auto const directory = Language().empty() ? std::filesystem::path() : LanguageDirectory(Language()) / "Fonts";
    return !directory.empty() && std::filesystem::is_directory(directory, ec) ? directory : std::filesystem::path();
}

bool RegisterFonts()
{
    static std::filesystem::path s_registered;
    auto const directory = XdgPaths::FindResource("Fonts");
    if (!directory || *directory == s_registered)
        return false;
    // Others take their place, for example after the first import.
    bool const again = !s_registered.empty();
    if (again)
        FcInitReinitialize();
    FcConfigAppFontAddDir(nullptr, reinterpret_cast<FcChar8 const*>(directory->c_str()));
    if (auto const other = LanguageFonts(); !other.empty())
        FcConfigAppFontAddDir(nullptr, reinterpret_cast<FcChar8 const*>(other.c_str()));
    s_registered = *directory;
    return again;
}

static std::string Escaped(std::string const& text)
{
    std::string escaped;
    for (char const c : text)
        escaped += c == '&' ? std::string("&amp;") : c == '<' ? std::string("&lt;") : std::string(1, c);
    return escaped;
}

void UseOwnFontConfiguration()
{
    auto const* runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!runtime || *runtime != '/')
        return;
    auto const file = std::filesystem::path(runtime) / "vitre32-fonts.conf";
    // What it would be without us. A nested session must not include itself.
    if (auto const* current = std::getenv("FONTCONFIG_FILE"); current && file == current)
        ::unsetenv("FONTCONFIG_FILE");
    std::string usual = "/etc/fonts/fonts.conf";
    if (auto* found = FcConfigGetFilename(nullptr, nullptr)) {
        usual = reinterpret_cast<char const*>(found);
        FcStrFree(found);
    }
    std::string text = "<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                       "<!-- Written by Vitre32 at the start of each session. -->\n<fontconfig>\n";
    text += "<include ignore_missing=\"yes\">" + Escaped(usual) + "</include>\n";
    if (auto const directory = XdgPaths::FindResource("Fonts"))
        text += "<dir>" + Escaped(directory->string()) + "</dir>\n";
    if (auto const other = LanguageFonts(); !other.empty()) {
        text += "<dir>" + Escaped(other.string()) + "</dir>\n";
        // For the letters that Tahoma and others lack, in all programs
        auto const usual = FontForLanguage("Segoe UI", 0).family;
        for (auto const* family : { "sans-serif", "Segoe UI", "Tahoma", "Microsoft Sans Serif" })
            text += std::string("<alias><family>") + family + "</family><default><family>" + usual + "</family></default></alias>\n";
    }
    for (auto const* family : { "Segoe UI", "Tahoma", "Microsoft Sans Serif" }) {
        text += std::string("<alias><family>") + family + "</family><accept>";
        for (auto const& other : LinkedFonts(family))
            text += "<family>" + other + "</family>";
        text += "</accept></alias>\n";
    }
    text += "<alias binding=\"same\"><family>MS Sans Serif</family><prefer><family>Microsoft Sans Serif</family></prefer></alias>\n";
    // Last, and so stronger than what other desktops have set for all fonts.
    auto const settings = FontSettings::Load(Theme {});
    if (settings.subpixels) {
        // As ClearType does: hinted from top to bottom only, with three times the
        // width in colors. Of all filters, this one came closest to a picture of it.
        text += "<match target=\"font\"><test name=\"scalable\"><bool>true</bool></test>"
                "<edit name=\"antialias\" mode=\"assign\"><bool>true</bool></edit>"
                "<edit name=\"hinting\" mode=\"assign\"><bool>true</bool></edit>"
                "<edit name=\"autohint\" mode=\"assign\"><bool>false</bool></edit>"
                "<edit name=\"hintstyle\" mode=\"assign\"><const>hintfull</const></edit>"
                "<edit name=\"rgba\" mode=\"assign\"><const>rgb</const></edit>"
                "<edit name=\"lcdfilter\" mode=\"assign\"><const>lcdlight</const></edit></match>\n";
        // The question of Wine without a name, as below
        text += "<match target=\"font\"><test name=\"family\" qual=\"all\"><string>no font has this name</string></test>"
                "<edit name=\"antialias\" mode=\"assign\"><bool>true</bool></edit>"
                "<edit name=\"rgba\" mode=\"assign\"><const>rgb</const></edit></match>\n";
    } else if (!settings.antialias) {
        for (auto const* family : { "Tahoma", "Microsoft Sans Serif", "MS Sans Serif", "Arial", "Verdana", "Times New Roman", "Courier New", "Lucida Console", "Marlett" })
            text += std::string("<match target=\"font\"><test name=\"family\"><string>") + family
                + "</string></test>"
                  "<edit name=\"antialias\" mode=\"assign\"><bool>false</bool></edit>"
                  "<edit name=\"hinting\" mode=\"assign\"><bool>true</bool></edit>"
                  "<edit name=\"autohint\" mode=\"assign\"><bool>false</bool></edit>"
                  "<edit name=\"hintstyle\" mode=\"assign\"><const>hintfull</const></edit>"
                  "<edit name=\"rgba\" mode=\"assign\"><const>none</const></edit></match>\n";
        // Wine asks how to draw fonts without naming one, and prefers the answer
        // to what its registry says. A test for "all" only holds without a name.
        text += "<match target=\"font\"><test name=\"family\" qual=\"all\"><string>no font has this name</string></test>"
                "<edit name=\"antialias\" mode=\"assign\"><bool>false</bool></edit>"
                "<edit name=\"rgba\" mode=\"assign\"><const>none</const></edit></match>\n";
    }
    text += "</fontconfig>\n";

    std::error_code ec;
    auto const unfinished = file.string() + ".new";
    if (!(std::ofstream(unfinished) << text).flush())
        return;
    std::filesystem::rename(unfinished, file, ec);
    if (!ec)
        ::setenv("FONTCONFIG_FILE", file.c_str(), 1);
}

}
