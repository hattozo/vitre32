// SPDX-License-Identifier: BSD-2-Clause
#include "XClipboard.h"

#include <xcb/xcbext.h>

#include <cstdlib>
#include <cstring>
#include <utility>

namespace Vitre {

static constexpr int s_patience = 500; // milliseconds for a program to hand over what was copied

XClipboard::XClipboard(wl_event_loop* loop, wlr_xwayland* xwayland, wlr_seat* seat)
    : m_xwayland(xwayland)
    // Its own, so that no event of the window manager is read by accident
    , m_connection(xcb_connect(xwayland->display_name, nullptr))
    , m_timer(wl_event_loop_add_timer(loop, [](void* data) {
        static_cast<XClipboard*>(data)->Leave();
        return 0; }, this))
{
    if (xcb_connection_has_error(m_connection)) {
        xcb_disconnect(std::exchange(m_connection, nullptr));
        return;
    }
    for (auto& selection : m_selections)
        selection.question = xcb_intern_atom(m_connection, 0, std::uint16_t(std::strlen(selection.name)), selection.name).sequence;
    static constexpr char active[] = "_NET_ACTIVE_WINDOW";
    m_activeQuestion = xcb_intern_atom(m_connection, 0, sizeof active - 1, active).sequence;
    xcb_flush(m_connection);
    m_source = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_connection), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XClipboard*>(data)->Read();
        return 0; }, this);
    m_copied.Connect(seat->events.set_selection, [this](void*) { m_selections[0].isNew = true; });
    m_marked.Connect(seat->events.set_primary_selection, [this](void*) { m_selections[1].isNew = true; });
}

XClipboard::~XClipboard()
{
    wl_event_source_remove(m_timer);
    if (m_source)
        wl_event_source_remove(m_source);
    if (m_connection)
        xcb_disconnect(m_connection);
}

void XClipboard::Activate(wlr_xwayland_surface* window, bool activated)
{
    if (activated) {
        // It only gives the keyboard to a window that it believes to be another one.
        if (m_left == window)
            Leave();
        m_left = nullptr;
        wlr_xwayland_surface_activate(window, true);
        Announce();
        return;
    }
    auto* manager = wlr_xwayland_get_xwm_connection(m_xwayland);
    if (!manager || !window->surface || !window->surface->mapped) {
        Forget(window);
        wlr_xwayland_surface_activate(window, false);
        return;
    }
    // Through the connection of wlroots, so that it can't come after what wlroots does next
    xcb_set_input_focus(manager, XCB_INPUT_FOCUS_POINTER_ROOT, XCB_INPUT_FOCUS_POINTER_ROOT, XCB_CURRENT_TIME);
    // Nothing is added to it, but whoever watches it hears of a change.
    if (m_activeWindow != XCB_ATOM_NONE)
        xcb_change_property(manager, XCB_PROP_MODE_APPEND, xcb_setup_roots_iterator(xcb_get_setup(manager)).data->root, m_activeWindow, XCB_ATOM_WINDOW, 32, 0, nullptr);
    xcb_flush(manager);
    m_left = window;
    wl_event_source_timer_update(m_timer, s_patience);
}

void XClipboard::Leave()
{
    if (auto* window = std::exchange(m_left, nullptr))
        wlr_xwayland_surface_activate(window, false);
}

void XClipboard::Forget(wlr_xwayland_surface const* window)
{
    if (m_left == window)
        Leave();
}

void XClipboard::Announce()
{
    if (!m_connection)
        return;
    for (auto& selection : m_selections) {
        if (selection.atom == XCB_ATOM_NONE || selection.question || !std::exchange(selection.isNew, false))
            continue;
        selection.question = xcb_get_selection_owner(m_connection, selection.atom).sequence;
    }
    xcb_flush(m_connection);
}

void XClipboard::Read()
{
    while (auto* event = xcb_poll_for_event(m_connection))
        std::free(event);
    if (xcb_connection_has_error(m_connection)) {
        wl_event_source_remove(std::exchange(m_source, nullptr));
        xcb_disconnect(std::exchange(m_connection, nullptr));
        return;
    }
    void* active = nullptr;
    xcb_generic_error_t* failure = nullptr;
    if (m_activeQuestion && xcb_poll_for_reply(m_connection, m_activeQuestion, &active, &failure)) {
        m_activeQuestion = 0;
        if (active)
            m_activeWindow = static_cast<xcb_intern_atom_reply_t*>(active)->atom;
        std::free(active);
        std::free(failure);
    }
    for (auto& selection : m_selections) {
        void* data = nullptr;
        xcb_generic_error_t* error = nullptr;
        if (!selection.question || !xcb_poll_for_reply(m_connection, selection.question, &data, &error))
            continue;
        selection.question = 0;
        std::free(error);
        if (!data)
            continue;
        if (selection.atom == XCB_ATOM_NONE) {
            selection.atom = static_cast<xcb_intern_atom_reply_t*>(data)->atom;
        } else if (auto const owner = static_cast<xcb_get_selection_owner_reply_t*>(data)->owner; owner != XCB_WINDOW_NONE) {
            // Only if it is wlroots, which stands for all Wayland programs
            auto* manager = wlr_xwayland_get_xwm_connection(m_xwayland);
            auto const* setup = manager ? xcb_get_setup(manager) : nullptr;
            if (setup && (owner & ~setup->resource_id_mask) == setup->resource_id_base) {
                xcb_set_selection_owner(manager, owner, selection.atom, XCB_CURRENT_TIME);
                xcb_flush(manager);
            } else {
                selection.isNew = true; // wlroots may be about to take it
            }
        }
        std::free(data);
    }
}

}
