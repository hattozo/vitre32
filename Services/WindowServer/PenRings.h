// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <vector>

namespace Vitre {

class Server;

// The rings that Windows Vista and 7 show where the pen touches the screen
class PenRings {
public:
    enum class Kind { Tap, DoubleTap, Button, ButtonTap, Hold };

    explicit PenRings(Server&);
    ~PenRings();
    PenRings(PenRings const&) = delete;
    PenRings& operator=(PenRings const&) = delete;

    void Show(Kind, double x, double y, int milliseconds = 350);
    void EndHold(); // it closes bit by bit

private:
    struct Ring {
        Kind kind;
        wlr_scene_buffer* buffer;
        std::uint32_t started;
        int length;
    };
    void Advance();
    static void Draw(Ring const&, double progress);

    Server& m_server;
    wl_event_source* m_timer;
    std::vector<Ring> m_rings;
};

}
