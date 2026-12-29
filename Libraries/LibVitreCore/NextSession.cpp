// SPDX-License-Identifier: BSD-2-Clause
#include "NextSession.h"

#include "XdgPaths.h"

namespace Vitre::NextSession {

static constexpr char const* s_section = "NextSession";

void SetEdition(ConfigFile& settings, std::string const& edition, std::string const& scheme)
{
    bool const isSame = settings.Get("Shell", "Edition").value_or("2000") == edition;
    settings.Remove(s_section, "Edition");
    settings.Remove(s_section, "Scheme");
    if (isSame) {
        settings.Set("Theme", "Scheme", scheme);
        return;
    }
    settings.Set(s_section, "Edition", edition);
    settings.Set(s_section, "Scheme", scheme);
}

void SetLanguage(ConfigFile& settings, std::string const& language)
{
    if (settings.Get("Shell", "Language").value_or("") == language)
        settings.Remove(s_section, "Language");
    else
        settings.Set(s_section, "Language", language);
}

std::string ChosenLanguage(ConfigFile const& settings)
{
    auto const next = settings.Get(s_section, "Language");
    return next ? *next : settings.Get("Shell", "Language").value_or("");
}

void SwitchEdition(ConfigFile& settings, std::string const& edition, std::string const& scheme)
{
    if (settings.Get("Shell", "Edition").value_or("2000") != edition) {
        // The user's own pictures stay.
        if (settings.Get("Desktop", "Wallpaper").value_or("/Vitre32/Windows/").find("/Vitre32/Windows/") != std::string::npos)
            settings.Remove("Desktop", "Wallpaper");
        settings.Remove("Desktop", "Color");
        settings.Remove("Sounds", "Scheme");
        settings.Remove("Theme", "Name");
        // Each version has shadows of its own.
        for (auto const* key : { "Shadows", "IconLabelShadows", "MenuShadows", "WindowShadows", "TooltipShadows" })
            settings.Remove("Appearance", key);
    }
    settings.Set("Shell", "Edition", edition);
    settings.Set("Theme", "Scheme", scheme);
}

void Apply()
{
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    auto const edition = settings.Get(s_section, "Edition").value_or("");
    auto const language = settings.Get(s_section, "Language");
    if (language) {
        language->empty() ? settings.Remove("Shell", "Language") : settings.Set("Shell", "Language", *language);
        settings.Remove(s_section, "Language");
    }
    if (edition.empty()) {
        if (language)
            settings.Save(path);
        return;
    }
    // Its artwork may be gone since.
    if (edition == "2000" || XdgPaths::FindImport(edition))
        SwitchEdition(settings, edition, settings.Get(s_section, "Scheme").value_or(""));
    settings.Remove(s_section, "Edition");
    settings.Remove(s_section, "Scheme");
    settings.Save(path);
}

}
