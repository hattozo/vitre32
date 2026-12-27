// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <xcb/xcb.h>

#include <array>

namespace Vitre {

// Tells X11 programs again of what was copied in a Wayland program. wlroots shows it to
// them at once, but only lets them read it while a window of X11 is active. Wine looks
// just once, right after it was copied, and would believe forever that there is nothing.
//
// In the other direction, wlroots only takes what a program of X11 copied while one of
// their windows is active. The Wine of Vinegar claims the clipboard at once, but leaves that
// in a buffer until anything wakes it, such as the property with the active window. So this
// wakes it when one leaves its window, of which wlroots only hears a moment later.
class XClipboard {
public:
    XClipboard(wl_event_loop*, wlr_xwayland*, wlr_seat*);
    ~XClipboard();
    XClipboard(XClipboard const&) = delete;
    XClipboard& operator=(XClipboard const&) = delete;

    // Instead of wlr_xwayland_surface_activate()
    void Activate(wlr_xwayland_surface*, bool activated);
    void Forget(wlr_xwayland_surface const*); // it goes away

private:
    void Read();
    void Announce();
    void Leave();

    struct Selection {
        char const* name;
        xcb_atom_t atom { XCB_ATOM_NONE };
        unsigned question { 0 }; // who has it, or before that, what its atom is
        bool isNew { false };    // since a window of X11 was active
    };
    wlr_xwayland* m_xwayland;
    xcb_connection_t* m_connection;
    wl_event_source* m_source { nullptr };
    std::array<Selection, 2> m_selections { Selection { "CLIPBOARD" }, Selection { "PRIMARY" } };
    wlr_xwayland_surface* m_left { nullptr }; // no longer active, which wlroots doesn't know yet
    wl_event_source* m_timer;
    xcb_atom_t m_activeWindow { XCB_ATOM_NONE };
    unsigned m_activeQuestion { 0 };
    WlListener m_copied;
    WlListener m_marked;
};

}
