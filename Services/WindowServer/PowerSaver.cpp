// SPDX-License-Identifier: BSD-2-Clause
#include "PowerSaver.h"

#include "Output.h"

#include <algorithm>
#include <climits>
#include <csignal>
#include <ctime>
#include <sys/wait.h>
#include <unistd.h>

namespace Vitre {

static std::int64_t Now()
{
    timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now); // stands still while the computer sleeps
    return std::int64_t(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
}

PowerSaver::PowerSaver(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<PowerSaver*>(data)->Check();
        return 0; }, this))
    , m_lastActivity(Now())
{
}

PowerSaver::~PowerSaver() { wl_event_source_remove(m_timer); }

void PowerSaver::LoadSettings(ConfigFile const& settings)
{
    // Tests have no time for minutes.
    int const unit = std::getenv("VITRE_TEST_POWER_SECONDS") ? 1 : 60;
    auto const read = [&](char const* key, int fallback) { return std::clamp(settings.GetInt("Power", key).value_or(fallback), 0, 24 * 60) * unit; };
    m_screenOffTimes[0] = read("ScreenOff", 20);
    m_suspendTimes[0] = read("Suspend", 0);
    m_screenOffTimes[1] = settings.GetInt("Power", "ScreenOffBattery") ? read("ScreenOffBattery", 0) : m_screenOffTimes[0];
    m_suspendTimes[1] = settings.GetInt("Power", "SuspendBattery") ? read("SuspendBattery", 0) : m_suspendTimes[0];
    // A window on another desktop is no screen of its own.
    if (std::getenv("VITRE_NESTED") || (!m_server.Session() && unit == 60))
        m_screenOffTimes[0] = m_screenOffTimes[1] = m_suspendTimes[0] = m_suspendTimes[1] = 0;
    UseTimes();
}

void PowerSaver::UseTimes()
{
    m_screenOff = m_screenOffTimes[m_onBattery];
    m_suspend = m_suspendTimes[m_onBattery];
    Check();
}

void PowerSaver::SetOnBattery(bool onBattery)
{
    if (onBattery == m_onBattery)
        return;
    m_onBattery = onBattery;
    m_lastActivity = Now(); // someone was there
    UseTimes();
}

void PowerSaver::NotifyActivity()
{
    m_lastActivity = Now();
    m_hasSuspended = false;
    if (m_isOff) {
        SetScreens(true);
        Check();
    }
}

void PowerSaver::SetInhibited(bool inhibited)
{
    m_inhibited = inhibited;
    m_lastActivity = Now(); // it begins again afterwards
    Check();
}

// Runs again when the next thing is due, and not after every movement of the
// mouse.
void PowerSaver::Check()
{
    // While somebody else uses the computer, nothing of that is seen here.
    if (auto const* session = m_server.Session(); session && !session->active)
        m_lastActivity = Now();
    auto const idle = Now() - m_lastActivity;
    if (!m_inhibited && m_screenOff && !m_isOff && idle >= m_screenOff * 1000ll)
        SetScreens(false);
    if (!m_inhibited && m_suspend && !m_hasSuspended && idle >= m_suspend * 1000ll) {
        m_hasSuspended = true;
        Suspend();
    }
    std::int64_t next = LLONG_MAX;
    if (m_screenOff && !m_isOff)
        next = std::min<std::int64_t>(next, m_screenOff * 1000ll - idle);
    if (m_suspend && !m_hasSuspended)
        next = std::min<std::int64_t>(next, m_suspend * 1000ll - idle);
    wl_event_source_timer_update(m_timer, m_inhibited || next == LLONG_MAX ? 0 : int(std::clamp<std::int64_t>(next, 10, 3600 * 1000)));
}

void PowerSaver::SetScreens(bool on)
{
    m_isOff = !on;
    for (auto const& output : m_server.Outputs()) {
        wlr_output_state state {};
        wlr_output_state_init(&state);
        wlr_output_state_set_enabled(&state, on);
        if (!wlr_output_commit_state(output->Handle(), &state))
            wlr_log(WLR_ERROR, "Could not turn %s %s", output->Handle()->name, on ? "on" : "off");
        wlr_output_state_finish(&state);
        if (on)
            wlr_output_schedule_frame(output->Handle());
    }
}

void PowerSaver::Suspend()
{
    // Its parent ends at once, so that nobody has to wait for it.
    pid_t const pid = ::fork();
    if (pid == 0) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        ::setsid();
        if (::fork() == 0) {
            ::execlp("sh", "sh", "-c", "exec </dev/null; systemctl --no-ask-password suspend 2>/dev/null || loginctl suspend 2>/dev/null || zzz", nullptr);
            ::_exit(127);
        }
        ::_exit(0);
    }
    if (pid > 0)
        ::waitpid(pid, nullptr, 0);
}

}
