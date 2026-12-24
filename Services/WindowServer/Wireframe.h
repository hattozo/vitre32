// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

namespace Vitre {

// The titlebar that flies between a window and its taskbar button, or its
// place when maximized, as DrawAnimatedRects() of Windows 2000 shows it.
class Wireframe {
public:
    Wireframe(Server const&, wlr_box const& from, wlr_box const& to, std::string title, WindowIcons::Pixels const* icon);
    ~Wireframe();
    Wireframe(Wireframe const&) = delete;
    Wireframe& operator=(Wireframe const&) = delete;

    // Returns false when it has arrived.
    bool Update(double milliseconds);

private:
    Server const& m_server;
    wlr_box m_from;
    wlr_box m_to;
    std::string m_title;
    std::optional<WindowIcons::Pixels> m_icon;
    wlr_scene_buffer* m_bar;
};

}
