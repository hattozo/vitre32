// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <LibVitreCore/ConfigFile.h>

namespace Vitre {

class Server;

// Turns the screens off, and lets the computer sleep, while nobody uses it:
//   [Power]
//   ScreenOff=20      minutes without input, 0 for never
//   Suspend=0         the same
//   ScreenOffBattery, SuspendBattery    instead of these on a battery
class PowerSaver {
public:
    explicit PowerSaver(Server&);
    ~PowerSaver();
    PowerSaver(PowerSaver const&) = delete;
    PowerSaver& operator=(PowerSaver const&) = delete;

    void LoadSettings(ConfigFile const&);
    void NotifyActivity();
    void SetOnBattery(bool);
    // While a video plays, for example
    void SetInhibited(bool);
    bool IsOff() const { return m_isOff; }

private:
    void Check();
    void SetScreens(bool on);
    static void Suspend();

    Server& m_server;
    wl_event_source* m_timer;
    void UseTimes();

    bool m_onBattery { false };
    int m_screenOffTimes[2] {}; // seconds, plugged in and on a battery
    int m_suspendTimes[2] {};
    int m_screenOff { 0 }; // of these
    int m_suspend { 0 };
    std::int64_t m_lastActivity { 0 }; // milliseconds
    bool m_inhibited { false };
    bool m_isOff { false };
    bool m_hasSuspended { false }; // only once until someone comes back
};

}
