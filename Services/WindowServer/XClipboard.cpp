// SPDX-License-Identifier: BSD-2-Clause
#include "XClipboard.h"

#include <xcb/xcbext.h>

#include <cstdlib>
#include <cstring>
#include <utility>

namespace Vitre {

XClipboard::XClipboard(wl_event_loop* loop, wlr_xwayland* xwayland, wlr_seat* seat)
    : m_xwayland(xwayland)
    // Its own, so that no event of the window manager is read by accident
    , m_connection(xcb_connect(xwayland->display_name, nullptr))
{
    if (xcb_connection_has_error(m_connection)) {
        xcb_disconnect(std::exchange(m_connection, nullptr));
        return;
    }
    for (auto& selection : m_selections)
        selection.question = xcb_intern_atom(m_connection, 0, std::uint16_t(std::strlen(selection.name)), selection.name).sequence;
    xcb_flush(m_connection);
    m_source = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_connection), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XClipboard*>(data)->Read();
        return 0; }, this);
    m_copied.Connect(seat->events.set_selection, [this](void*) { m_selections[0].isNew = true; });
    m_marked.Connect(seat->events.set_primary_selection, [this](void*) { m_selections[1].isNew = true; });
}

XClipboard::~XClipboard()
{
    if (m_source)
        wl_event_source_remove(m_source);
    if (m_connection)
        xcb_disconnect(m_connection);
}

void XClipboard::WindowActivated()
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
            }
        }
        std::free(data);
    }
}

}
