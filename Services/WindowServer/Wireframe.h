// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

#include <array>
#include <optional>

namespace Vitre32 {

// What a screen showed at one moment.
struct ScreenImage {
    wlr_box area {}; // in layout coordinates
    double scale { 1 };
    int width { 0 };
    int height { 0 };
    std::vector<std::uint32_t> pixels; // empty if they could not be read

    std::optional<std::uint32_t> At(int x, int y) const;
};

// The outline that flies between a window and its taskbar button, as
// SerenityOS's Window::start_minimize_animation() draws it: in the inverted
// colors of what is behind it.
class Wireframe {
public:
    Wireframe(Server const&, wlr_box const& from, wlr_box const& to);
    ~Wireframe();
    Wireframe(Wireframe const&) = delete;
    Wireframe& operator=(Wireframe const&) = delete;

    // Returns false when it has arrived.
    bool Update(double milliseconds, std::vector<ScreenImage> const& behind);

private:
    Server const& m_server;
    wlr_box m_from;
    wlr_box m_to;
    wlr_scene_tree* m_tree;
    std::array<wlr_scene_buffer*, 4> m_lines {}; // top, bottom, left, right
};

}
