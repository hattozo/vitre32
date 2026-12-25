// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

namespace Vitre {


class Output {
public:
    Output(Server&, wlr_output*);
    ~Output();

    wlr_output* Handle() const { return m_output; }
    wlr_box Area() const;                         // in layout coordinates
    wlr_box UsableArea() const { return m_usable; } // without panels

    wlr_buffer* LastImage() const { return m_image; } // may be null

    // Places the background and the layer surfaces, then refits the windows.
    void Arrange();
    void MoveTo(int x, int y); // in layout coordinates


private:
    Server& m_server;
    wlr_output* m_output;
    wlr_scene_output* m_sceneOutput { nullptr };
    wlr_scene_rect* m_background { nullptr };
    wlr_buffer* m_image { nullptr };
    wlr_box m_usable {};
    WlListener m_frame;
    WlListener m_commit;
    WlListener m_requestState;
    WlListener m_destroy;
};

}
