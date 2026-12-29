// SPDX-License-Identifier: BSD-2-Clause
#include "XPointer.h"

#include <xcb/record.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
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

    auto const* extension = xcb_get_extension_data(m_connection, &xcb_record_id);
    if (!extension || !extension->present)
        return;
    std::free(xcb_record_query_version_reply(m_connection, xcb_record_query_version(m_connection, 1, 13), nullptr));
    m_recorder = xcb_connect(display, nullptr);
    if (xcb_connection_has_error(m_recorder)) {
        xcb_disconnect(std::exchange(m_recorder, nullptr));
        return;
    }
    m_context = xcb_generate_id(m_connection);
    xcb_record_client_spec_t const all = XCB_RECORD_CS_ALL_CLIENTS;
    xcb_record_range_t range {};
    range.core_requests = { XCB_WARP_POINTER, XCB_WARP_POINTER };
    xcb_record_create_context(m_connection, m_context, 0, 1, 1, &all, &range);
    xcb_flush(m_connection);
    m_recorderSource = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_recorder), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XPointer*>(data)->ReadRequests();
        return 0; }, this);
}

void XPointer::Close(xcb_connection_t*& connection, wl_event_source*& source)
{
    if (source)
        wl_event_source_remove(std::exchange(source, nullptr));
    if (connection)
        xcb_disconnect(std::exchange(connection, nullptr));
}

// Only while a button is held in a window of X11
void XPointer::Watch(bool isWanted)
{
    if (!m_recorder || !m_connection || isWanted == (m_recording != 0))
        return;
    if (isWanted) {
        m_recording = xcb_record_enable_context(m_recorder, m_context).sequence;
        xcb_flush(m_recorder);
    } else {
        xcb_record_disable_context(m_connection, m_context);
        xcb_flush(m_connection);
        xcb_discard_reply(m_recorder, std::exchange(m_recording, 0));
    }
}

void XPointer::ReadRequests()
{
    if (!m_recorder)
        return;
    while (auto* event = xcb_poll_for_event(m_recorder))
        std::free(event);
    void* data = nullptr;
    xcb_generic_error_t* error = nullptr;
    while (m_recording && xcb_poll_for_reply(m_recorder, m_recording, &data, &error)) {
        auto* reply = static_cast<xcb_record_enable_context_reply_t*>(std::exchange(data, nullptr));
        std::free(std::exchange(error, nullptr));
        if (!reply) { // an error, after which there is nothing more
            m_recording = 0;
            break;
        }
        auto const* bytes = xcb_record_enable_context_data(reply);
        int const size = xcb_record_enable_context_data_length(reply);
        xcb_warp_pointer_request_t request;
        for (int at = 0; reply->category == 1 && !reply->client_swapped && at + int(sizeof request) <= size; at += int(sizeof request)) {
            std::memcpy(&request, bytes + at, sizeof request);
            if (request.major_opcode != XCB_WARP_POINTER)
                break;
            if (request.dst_window == m_window)
                m_putBack = Place { m_origin.x + request.dst_x, m_origin.y + request.dst_y };
            else if (request.dst_window == m_root)
                m_putBack = Place { double(request.dst_x), double(request.dst_y) };
            else
                continue;
            m_isHeld = m_isHeld || m_window; // from now on, each move waits
        }
        std::free(reply);
    }
    if (xcb_connection_has_error(m_recorder)) {
        m_recording = 0;
        Close(m_recorder, m_recorderSource);
    }
}

XPointer::~XPointer()
{
    wl_event_source_remove(m_timer);
    Close(m_recorder, m_recorderSource);
    Close(m_connection, m_source);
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
    m_lastTime = time;
    if (!m_window || (!m_isHeld && m_quiet > s_quiet && std::chrono::steady_clock::now() - m_lastAnswer < s_probe)) {
        m_lastMove = by; // which is made at once
        return false;
    }
    m_waiting.push_back({ by, time });
    if (m_question)
        Read(); // xcb may have the answer already, which nothing else would tell
    if (!m_question && !m_waiting.empty())
        Ask();
    return true;
}

// A new drag, or none
void XPointer::Begin(std::uint32_t window)
{
    // While xcb sends something, it also reads what has come: the event loop would never hear of an
    // answer that arrives then, and all moves would wait for it for ever.
    if (m_question)
        xcb_discard_reply(m_connection, std::exchange(m_question, 0));
    m_window = window;
    m_isHeld = false;
    m_quiet = 0;
    m_attempts = 0;
    m_suspected.reset();
    m_putBack.reset();
    m_lastMove = m_correction = {};
    m_told = { std::floor(m_seat->pointer_state.sx), std::floor(m_seat->pointer_state.sy) };
    Watch(window != 0);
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

void XPointer::Warped()
{
    if (!m_window || m_window != Window())
        return;
    // Or this would follow the pointer to where it is already
    m_told = { std::floor(m_seat->pointer_state.sx), std::floor(m_seat->pointer_state.sy) };
    m_isHeld = true;
    m_hasMoved = true;
    m_attempts = s_attempts;
    m_suspected.reset();
}

void XPointer::Finish()
{
    MakeMoves();
    Begin(0);
    wl_event_source_timer_update(m_timer, 0);
}

void XPointer::MakeMoves()
{
    auto const all = Rest();
    auto const correction = std::exchange(m_correction, {});
    m_lastMove = { all.x - correction.x, all.y - correction.y };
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
        Close(m_connection, m_source);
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
    if (reply) {
        m_origin = { double(reply->root_x - reply->win_x), double(reply->root_y - reply->win_y) };
        m_root = reply->root;
    }
    std::free(reply);
    std::free(error);
    ReadRequests(); // those before this answer
    if (!m_window || m_window != Window()) {
        Finish();
        return;
    }
    if (m_hasMoved) { // so it is not known which of the moves X has answered to
        Ask();
        return;
    }
    m_lastAnswer = std::chrono::steady_clock::now();
    auto const isNear = [](Place one, Place other) { return std::abs(one.x - other.x) <= 1 && std::abs(one.y - other.y) <= 1; };
    if (Place const there = m_putBack ? Place { m_putBack->x - m_origin.x, m_putBack->y - m_origin.y } : now; m_putBack && !isNear(now, there)) {
        // The last move came right after the pointer was put back, and was meant from there.
        Place const wanted { there.x + m_lastMove.x, there.y + m_lastMove.y };
        if (!isNear(wanted, now)) {
            m_correction = { wanted.x - m_told.x, wanted.y - m_told.y };
            m_waiting.insert(m_waiting.begin(), { m_correction, m_lastTime });
        }
    } else if (!isNear(now, m_told)) {
        // X may not have heard of the last move yet, but it has when it answers again.
        if (auto const before = std::exchange(m_suspected, now); !m_putBack && (!before || before->x != now.x || before->y != now.y)) {
            Ask();
            return;
        }
        m_follow({ now.x - m_told.x, now.y - m_told.y });
        m_told = now;
        m_isHeld = true;
    }
    m_putBack.reset();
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
