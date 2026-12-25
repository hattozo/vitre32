// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <vector>

namespace Vitre {

class Server;

// The pointer over text. Windows draws it by inverting the screen, so that it
// is black on light areas and white on dark ones. Nothing in Wayland can do
// that, so this reads what is below and makes a new image from it.
class TextCursor {
public:
    TextCursor(Server&, wlr_cursor*);
    ~TextCursor();
    TextCursor(TextCursor const&) = delete;
    TextCursor& operator=(TextCursor const&) = delete;

    // Returns false for other pointers. Only those that are nothing but black
    // are inverted, so other themes keep their colors.
    bool Show(wlr_xcursor_manager*, char const* name);
    void Hide() { m_image = nullptr; }
    // The pointer moved, or the screen changed.
    void Update();

private:
    void Draw();
    // The colors under the image, or nothing if they are not known. Those
    // outside of the screen are transparent.
    std::vector<std::uint32_t> Below(wlr_output*, float scale) const;

    Server& m_server;
    wlr_cursor* m_cursor;
    wlr_xcursor_manager* m_theme { nullptr };
    wlr_xcursor_image const* m_image { nullptr };
    std::string m_name;
    float m_scale { 0 };
    std::vector<std::uint32_t> m_shown;
    wl_event_source* m_timer;
    bool m_waiting { false }; // reading the screen on every motion would be too much
    bool m_again { false };
};

}
