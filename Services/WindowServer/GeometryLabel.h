// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"
#include "Shadow.h"

namespace Vitre32 {

// Shows a window's position and size in its middle while the user moves or
// resizes it, as SerenityOS's WindowGeometryOverlay does.
class GeometryLabel {
public:
    explicit GeometryLabel(Server const&);
    ~GeometryLabel();
    GeometryLabel(GeometryLabel const&) = delete;
    GeometryLabel& operator=(GeometryLabel const&) = delete;

    // Both in layout coordinates; `outer` includes the window's frame.
    void Update(wlr_box const& content, wlr_box const& outer, bool force = false);

private:
    void Draw();

    Server const& m_server;
    wlr_scene_tree* m_tree;
    wlr_scene_buffer* m_buffer;
    std::unique_ptr<Shadow> m_frame; // if the theme has an image for it
    std::string m_text;
    int m_width { 0 }; // of everything
    int m_height { 0 };
};

}
