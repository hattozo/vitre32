// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <xcb/xcb.h>

#include <array>

namespace Vitre {

// Tells X11 programs again of what was copied in a Wayland program. wlroots shows it to
// them at once, but only lets them read it while a window of X11 is active. Wine looks
// just once, right after it was copied, and would believe forever that there is nothing.
class XClipboard {
public:
    XClipboard(wl_event_loop*, wlr_xwayland*, wlr_seat*);
    ~XClipboard();
    XClipboard(XClipboard const&) = delete;
    XClipboard& operator=(XClipboard const&) = delete;

    void WindowActivated(); // one of X11

private:
    void Read();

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
    WlListener m_copied;
    WlListener m_marked;
};

}
