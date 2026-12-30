// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

#include <set>

struct wlr_xwayland;
struct wlr_xwayland_surface;

namespace Vitre {

class XClipboard;

// Runs X11 programs through Xwayland.
//
// It starts together with Vitre32, and not on demand: Xwayland accepts programs
// before its window manager, which is wlroots, is ready. The window of a program
// that is this quick would never be seen. So `ready` is when to start any.
class Xwayland {
public:
    // Null if Xwayland is not installed, or wlroots was built without it.
    static std::unique_ptr<Xwayland> Create(Server&, wlr_compositor*, wlr_xwayland_server*, std::function<void()> ready);
    ~Xwayland();
    Xwayland(Xwayland const&) = delete;
    Xwayland& operator=(Xwayland const&) = delete;

    char const* DisplayName() const;
    // Tells X11 programs which part of the screen the panels leave free.
    void UpdateWorkArea();
    // Tells them which screen is the main one. Many place their windows there,
    // and measure how large a maximized window may be.
    void UpdatePrimaryScreen();
    // Wine remembers the screens for as long as anything of it runs, also into
    // the next session, and only looks again when they change.
    void NoticeProgram(wlr_xwayland_surface*);

private:
    Xwayland(Server&, wlr_xwayland*, std::function<void()> ready);

    Server& m_server;
    wlr_xwayland* m_xwayland;
    bool m_ready { false };
    bool m_toldWorkAreas { false };
    wl_event_source* m_primaryTimer { nullptr };
    int m_primaryAttempts { 0 };
    std::set<int> m_knownPrograms; // process ids
    WlListener m_readyListener;
    WlListener m_newSurface;
    std::unique_ptr<XClipboard> m_clipboard;
};

}
