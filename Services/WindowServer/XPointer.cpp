// SPDX-License-Identifier: BSD-2-Clause
#include "XPointer.h"

#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace Vitre {

static constexpr int s_pause = 3;     // milliseconds until it asks again, as the program needs a moment
static constexpr int s_attempts = 15; // after the last move
static constexpr int s_longPause = 12; // from then on: a busy program may take its time to put it back
static constexpr int s_quiet = 100;   // answers without a surprise, after which most moves no longer wait
static constexpr auto s_probe = std::chrono::milliseconds(40); // but one that often

XPointer::XPointer(wl_event_loop* loop, wlr_seat* seat, char const* display, std::function<void(Place, std::uint32_t)> move, std::function<void(Place)> follow)
    : m_seat(seat)
    , m_move(std::move(move))
    , m_follow(std::move(follow))
    , m_timer(wl_event_loop_add_timer(loop, [](void* data) {
        static_cast<XPointer*>(data)->Ask();
        return 0; }, this))
{
    // One of its own: the answers would otherwise be read together with the events of the
    // window manager, which then nobody looks at.
    m_connection = xcb_connect(display, nullptr);
    if (xcb_connection_has_error(m_connection)) {
        xcb_disconnect(m_connection);
        m_connection = nullptr;
        return;
    }
    m_source = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_connection), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XPointer*>(data)->Read();
        return 0; }, this);
}

XPointer::~XPointer()
{
    wl_event_source_remove(m_timer);
    if (m_source)
        wl_event_source_remove(m_source);
    if (m_connection)
        xcb_disconnect(m_connection);
}

std::uint32_t XPointer::Window() const
{
    auto const& state = m_seat->pointer_state;
    if (!m_connection || state.button_count == 0 || !state.focused_surface || m_seat->drag)
        return 0;
    auto const* window = wlr_xwayland_surface_try_from_wlr_surface(state.focused_surface);
    return window ? window->window_id : 0;
}

bool XPointer::Hold(Place by, std::uint32_t time)
{
    if (auto const window = Window(); window != m_window || !window)
        Begin(window);
    if (!m_window || (!m_isHeld && m_quiet > s_quiet && std::chrono::steady_clock::now() - m_lastAnswer < s_probe))
        return false;
    m_waiting.push_back({ by, time });
    if (!m_question)
        Ask();
    return true;
}

// A new drag, or none
void XPointer::Begin(std::uint32_t window)
{
    m_window = window;
    m_isHeld = false;
    m_quiet = 0;
    m_attempts = 0;
    m_suspected.reset();
    m_told = { std::floor(m_seat->pointer_state.sx), std::floor(m_seat->pointer_state.sy) };
}

XPointer::Place XPointer::Rest() const
{
    Place all {};
    for (auto const& move : m_waiting) {
        all.x += move.by.x;
        all.y += move.by.y;
    }
    return all;
}

void XPointer::Moved()
{
    if (!m_window || m_window != Window())
        return;
    m_told = { std::floor(m_seat->pointer_state.sx), std::floor(m_seat->pointer_state.sy) };
    m_attempts = s_attempts;
    m_hasMoved = true;
    m_suspected.reset();
    if (!m_question)
        Ask();
}

void XPointer::Finish()
{
    MakeMoves();
    Begin(0);
    wl_event_source_timer_update(m_timer, 0);
}

void XPointer::MakeMoves()
{
    for (auto const& move : std::exchange(m_waiting, {}))
        m_move(move.by, move.time); // which calls Moved()
}

void XPointer::Ask()
{
    if (m_question || !m_window || m_window != Window())
        return;
    // X hears of the move first: it reads what is there from us before it answers.
    if (m_seat->pointer_state.focused_client)
        wl_client_flush(m_seat->pointer_state.focused_client->client);
    m_hasMoved = false;
    m_question = xcb_query_pointer(m_connection, m_window).sequence;
    xcb_flush(m_connection);
}

void XPointer::Read()
{
    while (auto* event = xcb_poll_for_event(m_connection))
        std::free(event);
    if (xcb_connection_has_error(m_connection)) {
        wl_event_source_remove(std::exchange(m_source, nullptr));
        xcb_disconnect(std::exchange(m_connection, nullptr));
        m_question = 0;
        Finish();
        return;
    }
    if (m_question)
        Answered();
}

void XPointer::Answered()
{
    void* data = nullptr;
    xcb_generic_error_t* error = nullptr;
    if (!xcb_poll_for_reply(m_connection, m_question, &data, &error))
        return;
    m_question = 0;
    auto* reply = static_cast<xcb_query_pointer_reply_t*>(data);
    Place const now { reply ? double(reply->win_x) : m_told.x, reply ? double(reply->win_y) : m_told.y };
    std::free(reply);
    std::free(error);
    if (!m_window || m_window != Window()) {
        Finish();
        return;
    }
    if (m_hasMoved) { // so it is not known which of the moves X has answered to
        Ask();
        return;
    }
    m_lastAnswer = std::chrono::steady_clock::now();
    if (std::abs(now.x - m_told.x) > 1 || std::abs(now.y - m_told.y) > 1) {
        // X may not have heard of the last move yet, but it has when it answers again.
        if (auto const before = std::exchange(m_suspected, now); !before || before->x != now.x || before->y != now.y) {
            Ask();
            return;
        }
        m_follow({ now.x - m_told.x, now.y - m_told.y });
        m_told = now;
        m_isHeld = true;
    }
    m_suspected.reset();
    if (!m_waiting.empty()) {
        ++m_quiet;
        MakeMoves();
    } else {
        // For as long as the button is held
        m_attempts = std::max(0, m_attempts - 1);
        wl_event_source_timer_update(m_timer, m_attempts > 0 ? s_pause : s_longPause);
    }
}

}
