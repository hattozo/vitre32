// SPDX-License-Identifier: BSD-2-Clause
#include "Curtain.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Server.h"
#include "SessionLock.h"
#include "Toplevel.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace Vitre {

static constexpr int Step = 15;
static constexpr int LookAgain = 20;
static constexpr int LongestStart = 15000; // something may be wrong, which has to be seen
static constexpr int LongestReturn = 4000;
static constexpr int Settling = 150;       // until all of it is drawn
static constexpr int LongestWait = 5000;   // for a program that closed it and is gone

static std::int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

Curtain::Curtain(Server& server)
    : m_server(server)
{
    float const clear[4] = { 0, 0, 0, 0 };
    m_black = wlr_scene_rect_create(server.LayerTree(Layer::Curtain), 1, 1, clear);
    wlr_scene_node_set_enabled(&m_black->node, false);
    m_timer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<Curtain*>(data)->Tick();
        return 0; }, this);
}

Curtain::~Curtain() { wl_event_source_remove(m_timer); }

bool Curtain::IsWanted() const { return m_server.AnimatesWindows() && XdgPaths::IsSince("Vista"); }

void Curtain::Begin()
{
    if (!IsWanted())
        return;
    m_isBeginning = true;
    m_goal = 1;
    m_begin = Now();
    m_until = m_begin + LongestStart;
    Show(1);
    wl_event_source_timer_update(m_timer, LookAgain);
}

void Curtain::Leave()
{
    if (!IsWanted())
        return;
    m_isBeginning = false;
    m_goal = 1;
    Show(1);
    wl_event_source_timer_update(m_timer, 0); // nobody sees it
    for (auto const& then : std::exchange(m_then, {}))
        then();
}

void Curtain::Return()
{
    if (!IsWanted())
        return;
    m_isBeginning = true;
    m_isReturning = true;
    m_readySince = 0;
    m_goal = 1;
    m_begin = Now();
    m_until = m_begin + LongestReturn;
    Show(1);
    wl_event_source_timer_update(m_timer, LookAgain);
}

// Something that covers the screen, or a window that wants an answer
bool Curtain::IsReady() const
{
    if (m_server.Lock().IsLocked())
        return m_server.Lock().HasSurface();
    if (m_isReturning && m_hadDesktop)
        return HasDesktop();
    auto const& windows = m_server.Toplevels();
    return HasDesktop() || std::any_of(windows.begin(), windows.end(), [](auto const& window) { return window->IsMapped(); });
}

bool Curtain::HasDesktop() const
{
    bool hasDesktop = false;
    bool hasPanel = false;
    for (auto const& surface : m_server.LayerSurfaces()) {
        auto const* handle = surface->Handle();
        if (!handle->surface->mapped)
            continue;
        hasDesktop = hasDesktop || handle->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
        hasPanel = hasPanel || handle->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }
    return hasDesktop && hasPanel;
}

void Curtain::Close(std::function<void()> then)
{
    if (!IsWanted()) {
        then();
        return;
    }
    m_then.push_back(std::move(then));
    m_hadDesktop = m_hadDesktop || HasDesktop();
    m_isBeginning = false;
    m_isDrawn = false;
    m_goal = 1;
    m_until = Now() + LongestWait;
    m_lastTick = Now();
    wl_event_source_timer_update(m_timer, 1);
}

void Curtain::Open(bool atOnce)
{
    // Until there is something to be seen, it stays closed.
    if (atOnce && m_isBeginning) {
        m_opensAtOnce = true;
        return;
    }
    if (m_goal == 0)
        return;
    m_isBeginning = false;
    m_goal = 0;
    // A moment for the first picture of what is behind it
    m_lastTick = Now() + 60;
    wl_event_source_timer_update(m_timer, 60);
    m_server.GetInput().SetCursor("default");
    m_server.GetInput().Refresh();
}

void Curtain::Tick()
{
    auto const now = Now();
    if (m_isBeginning) {
        if (!IsReady())
            m_readySince = 0;
        else if (m_readySince == 0)
            m_readySince = now;
        bool const isReady = m_readySince > 0 && (!m_isReturning || now - m_readySince >= Settling);
        if (isReady || now >= m_until) {
            // Only real screens show how long that is.
            Log(LogLevel::Info, "WindowServer", "The screen was dark for " + std::to_string(now - m_begin) + " ms until the desktop was there");
            m_isReturning = false;
            m_readySince = 0;
            m_hadDesktop = m_hadDesktop || HasDesktop();
            Open();
            if (std::exchange(m_opensAtOnce, false))
                m_level = Step / double(OpenTime); // the next tick takes the rest
        } else {
            wl_event_source_timer_update(m_timer, LookAgain);
        }
        return;
    }
    double const step = double(std::max<std::int64_t>(0, now - m_lastTick)) / (m_goal > 0 ? CloseTime : OpenTime);
    m_lastTick = std::max(now, m_lastTick);
    Show(m_goal > m_level ? std::min(m_goal, m_level + step) : std::max(m_goal, m_level - step));
    if (m_level != m_goal) {
        wl_event_source_timer_update(m_timer, Step);
        return;
    }
    if (m_goal == 0)
        return;
    // The last picture of a session has to be really dark, so it is drawn first.
    if (!std::exchange(m_isDrawn, true)) {
        wl_event_source_timer_update(m_timer, 40);
        return;
    }
    for (auto const& then : std::exchange(m_then, {}))
        then();
    // Nobody may be left to open it. A frozen picture is to stay.
    if (m_goal == 0)
        return;
    if (now >= m_until && !m_server.IsFrozen())
        Open();
    else
        wl_event_source_timer_update(m_timer, 250);
}

void Curtain::Show(double level)
{
    bool const wasDark = m_level >= 1;
    m_level = level;
    float const color[4] = { 0, 0, 0, float(level) };
    wlr_scene_rect_set_color(m_black, color);
    wlr_scene_node_set_enabled(&m_black->node, level > 0);
    if (level >= 1 && !wasDark)
        m_server.GetInput().HideCursor();
}

void Curtain::OutputsChanged()
{
    wlr_box all {};
    wlr_output_layout_get_box(m_server.OutputLayout(), nullptr, &all);
    wlr_scene_rect_set_size(m_black, std::max(1, all.width), std::max(1, all.height));
    wlr_scene_node_set_position(&m_black->node, all.x, all.y);
}

}
