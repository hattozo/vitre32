// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

struct wlr_xwayland;

namespace Vitre {

// Runs X11 programs through Xwayland.
//
// It starts together with Vitre32, and not on demand: Xwayland accepts programs
// before its window manager, which is wlroots, is ready. The window of a program
// that is this quick would never be seen. So `ready` is when to start any.
class Xwayland {
public:
    // Null if Xwayland is not installed, or wlroots was built without it.
    static std::unique_ptr<Xwayland> Create(Server&, wlr_compositor*, std::function<void()> ready);
    ~Xwayland();
    Xwayland(Xwayland const&) = delete;
    Xwayland& operator=(Xwayland const&) = delete;

    char const* DisplayName() const;
    // Tells X11 programs which part of the screen the panels leave free.
    void UpdateWorkArea();

private:
    Xwayland(Server&, wlr_xwayland*, std::function<void()> ready);

    Server& m_server;
    wlr_xwayland* m_xwayland;
    bool m_ready { false };
    bool m_toldWorkAreas { false };
    WlListener m_readyListener;
    WlListener m_newSurface;
};

}
