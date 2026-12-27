// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace Vitre {

// What the taskbar does about power, from [Power]. Power Options changes it.
struct PowerOptions {
    enum class Do { Nothing, Ask, StandBy, Hibernate, ShutDown };
    Do powerButton { Do::Ask };
    Do sleepButton { Do::StandBy };
    Do lid { Do::StandBy };
    // In percent, 0 for never. The second one leaves a minute to save.
    int low { 10 };
    int critical { XdgPaths::IsSince("Vista") ? 5 : 3 };
    int reserve { 7 }; // since Windows 7, when a window says that it is about to happen
    Do whenCritical { Do::StandBy };
    // Of power-profiles-daemon: "power-saver", "balanced", "performance", or empty
    // to leave it as it is.
    std::string profile;
    std::string profileOnBattery;

    static constexpr std::string_view Names[] = { "Nothing", "Ask", "StandBy", "Hibernate", "ShutDown" };

    static PowerOptions Load(ConfigFile const& settings)
    {
        PowerOptions options;
        auto const read = [&](char const* key, Do& value) {
            auto const text = settings.Get("Power", key).value_or("");
            for (std::size_t i = 0; i < std::size(Names); ++i)
                value = text == Names[i] ? Do(i) : value;
        };
        read("PowerButton", options.powerButton);
        read("SleepButton", options.sleepButton);
        read("LidClosed", options.lid);
        read("CriticalAction", options.whenCritical);
        options.low = std::clamp(settings.GetInt("Power", "LowBattery").value_or(options.low), 0, 100);
        options.critical = std::clamp(settings.GetInt("Power", "CriticalBattery").value_or(options.critical), 0, 100);
        options.reserve = std::clamp(settings.GetInt("Power", "ReserveBattery").value_or(options.reserve), 0, 100);
        options.profile = settings.Get("Power", "Profile").value_or("");
        options.profileOnBattery = settings.Get("Power", "ProfileBattery").value_or("");
        return options;
    }
};

}
