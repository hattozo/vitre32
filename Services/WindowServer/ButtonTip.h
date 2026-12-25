// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Frame.h"

namespace Vitre {

class Toplevel;

// Says what a button in a titlebar does, once the pointer rests on it. Only since
// Windows Vista.
class ButtonTip {
public:
    explicit ButtonTip(Server&);
    ~ButtonTip();
    ButtonTip(ButtonTip const&) = delete;
    ButtonTip& operator=(ButtonTip const&) = delete;

    // The pointer is over this button of the window, or over none (-1).
    void Hover(Toplevel const*, int button);
    // Until the pointer comes to another button
    void Hide();

private:
    void Show();

    Server& m_server;
    Toplevel const* m_window { nullptr };
    int m_button { -1 };
    wlr_scene_buffer* m_buffer { nullptr }; // null while it can't be seen
    wl_event_source* m_timer;
};

}
