// SPDX-License-Identifier: BSD-2-Clause
#include "PowerSaver.h"

#include "Output.h"

#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <climits>
#include <csignal>
#include <ctime>
#include <sys/wait.h>
#include <unistd.h>

namespace Vitre {

// How dark, and how long that takes. An estimate, as no virtual machine shows it.
static constexpr double s_dark = 0.65;
static constexpr int s_fadeStep = 20;
static constexpr int s_fadeTime = 700;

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
    float const clear[4] = { 0, 0, 0, 0 };
    m_shade = wlr_scene_rect_create(server.LayerTree(Layer::Curtain), 1, 1, clear);
    wlr_scene_node_set_enabled(&m_shade->node, false);
    m_fade = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<PowerSaver*>(data)->FadeOn();
        return 0; }, this);
}

PowerSaver::~PowerSaver()
{
    wl_event_source_remove(m_timer);
    wl_event_source_remove(m_fade);
}

void PowerSaver::OutputsChanged()
{
    wlr_box all {};
    wlr_output_layout_get_box(m_server.OutputLayout(), nullptr, &all);
    wlr_scene_rect_set_size(m_shade, std::max(1, all.width), std::max(1, all.height));
    wlr_scene_node_set_position(&m_shade->node, all.x, all.y);
}

void PowerSaver::Darken(double level)
{
    m_level = level;
    float const color[4] = { 0, 0, 0, float(level) };
    wlr_scene_rect_set_color(m_shade, color);
    wlr_scene_node_set_enabled(&m_shade->node, level > 0);
}

void PowerSaver::FadeOn()
{
    if (m_level <= 0 || m_level >= s_dark)
        return; // somebody came back, or it is as dark as it gets
    Darken(std::min(s_dark, m_level + s_dark * s_fadeStep / s_fadeTime));
    wl_event_source_timer_update(m_fade, s_fadeStep);
}

void PowerSaver::LoadSettings(ConfigFile const& settings)
{
    // Tests have no time for minutes.
    int const unit = std::getenv("VITRE_TEST_POWER_SECONDS") ? 1 : 60;
    auto const read = [&](char const* key, int fallback) { return std::clamp(settings.GetInt("Power", key).value_or(fallback), 0, 24 * 60) * unit; };
    m_screenOffTimes[0] = read("ScreenOff", 20);
    m_suspendTimes[0] = read("Suspend", 0);
    m_screenOffTimes[1] = settings.GetInt("Power", "ScreenOffBattery") ? read("ScreenOffBattery", 0) : m_screenOffTimes[0];
    m_suspendTimes[1] = settings.GetInt("Power", "SuspendBattery") ? read("SuspendBattery", 0) : m_suspendTimes[0];
    // The first version that did so by itself. Its usual plan takes half of the time.
    if (XdgPaths::IsSince("7")) {
        m_dimTimes[0] = settings.GetInt("Power", "Dim") ? read("Dim", 0) : m_screenOffTimes[0] / 2;
        m_dimTimes[1] = settings.GetInt("Power", "DimBattery") ? read("DimBattery", 0) : settings.GetInt("Power", "Dim") ? m_dimTimes[0] : m_screenOffTimes[1] / 2;
    } else {
        m_dimTimes[0] = m_dimTimes[1] = 0;
    }
    // A window on another desktop is no screen of its own.
    if (std::getenv("VITRE_NESTED") || (!m_server.Session() && unit == 60))
        m_screenOffTimes[0] = m_screenOffTimes[1] = m_suspendTimes[0] = m_suspendTimes[1] = m_dimTimes[0] = m_dimTimes[1] = 0;
    UseTimes();
}

void PowerSaver::UseTimes()
{
    m_screenOff = m_screenOffTimes[m_onBattery];
    m_suspend = m_suspendTimes[m_onBattery];
    m_dim = m_dimTimes[m_onBattery];
    if (m_dim && m_screenOff && m_dim >= m_screenOff)
        m_dim = m_screenOff / 2; // it never would, otherwise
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
    bool const wasDim = m_level > 0;
    if (wasDim)
        Darken(0);
    if (m_isOff)
        SetScreens(true);
    else if (!wasDim)
        return;
    Check();
}

void PowerSaver::SetInhibited(bool inhibited)
{
    if (inhibited == m_inhibited)
        return;
    m_inhibited = inhibited;
    m_lastActivity = Now(); // it begins again afterwards
    if (m_level > 0)
        Darken(0);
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
    if (!m_inhibited && m_dim && !m_isOff && m_level <= 0 && idle >= m_dim * 1000ll) {
        OutputsChanged();
        Darken(0.01);
        wl_event_source_timer_update(m_fade, s_fadeStep);
    }
    if (!m_inhibited && m_screenOff && !m_isOff && idle >= m_screenOff * 1000ll)
        SetScreens(false);
    if (!m_inhibited && m_suspend && !m_hasSuspended && idle >= m_suspend * 1000ll) {
        m_hasSuspended = true;
        Suspend();
    }
    std::int64_t next = LLONG_MAX;
    if (m_screenOff && !m_isOff)
        next = std::min<std::int64_t>(next, m_screenOff * 1000ll - idle);
    if (m_dim && !m_isOff && m_level <= 0)
        next = std::min<std::int64_t>(next, m_dim * 1000ll - idle);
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
