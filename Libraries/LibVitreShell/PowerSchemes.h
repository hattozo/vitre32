// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QCoreApplication>
#include <QString>

#include <iterator>
#include <string>

namespace Vitre {

// The power schemes of Windows: minutes until the screen turns off and until
// standby, 0 for never.
struct PowerScheme {
    char const* name;
    int screen;
    int standby;
    int screenBattery; // the same on a battery
    int standbyBattery;
};
inline constexpr PowerScheme PowerSchemes[] = {
    { QT_TRANSLATE_NOOP("PowerSchemes", "Home/Office Desk"), 20, 0, 5, 5 },
    { QT_TRANSLATE_NOOP("PowerSchemes", "Portable/Laptop"), 15, 20, 5, 5 },
    { QT_TRANSLATE_NOOP("PowerSchemes", "Presentation"), 0, 0, 0, 0 },
    { QT_TRANSLATE_NOOP("PowerSchemes", "Always On"), 20, 0, 15, 0 },
    { QT_TRANSLATE_NOOP("PowerSchemes", "Minimal Power Management"), 15, 0, 5, 5 },
    { QT_TRANSLATE_NOOP("PowerSchemes", "Max Battery"), 1, 2, 1, 2 },
};

inline QString NameOf(PowerScheme const& scheme) { return QCoreApplication::translate("PowerSchemes", scheme.name); }

// The one with these times while plugged in, or -1. Two are alike, so `preferred` is the name of
// the one that was chosen.
inline int FindPowerScheme(int screen, int standby, std::string const& preferred)
{
    int found = -1;
    for (int i = int(std::size(PowerSchemes)) - 1; i >= 0; --i) {
        if (PowerSchemes[i].screen != screen || PowerSchemes[i].standby != standby)
            continue;
        found = i;
        if (preferred == PowerSchemes[i].name)
            break;
    }
    return found;
}
inline int CurrentPowerScheme(ConfigFile const& settings)
{
    return FindPowerScheme(settings.GetInt("Power", "ScreenOff").value_or(20), settings.GetInt("Power", "Suspend").value_or(0), settings.Get("Power", "Scheme").value_or(""));
}
inline void SetPowerScheme(ConfigFile& settings, PowerScheme const& scheme)
{
    settings.Set("Power", "ScreenOff", std::to_string(scheme.screen));
    settings.Set("Power", "Suspend", std::to_string(scheme.standby));
    settings.Set("Power", "ScreenOffBattery", std::to_string(scheme.screenBattery));
    settings.Set("Power", "SuspendBattery", std::to_string(scheme.standbyBattery));
    settings.Set("Power", "Scheme", scheme.name);
}

}
