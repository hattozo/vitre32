// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <cstdint>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

struct xcb_connection_t;

namespace Vitre {

// Many X11 programs hold the pointer where it is while one drags, such as editors of 3D
// scenes that turn their camera: they put it back after every move. Wayland has nothing
// like that, and Xwayland only pretends it while the pointer is hidden. So, while a
// button is held in a window of X11, this asks X where its pointer is, and if a program
// has put it elsewhere, the real one follows.
//
// Each move waits for the answer (some 0.1 ms), as it counts from where the program has put
// the pointer. After a while without any of this, only a few still do, in case the program
// was only slow to begin.
class XPointer {
public:
    struct Place {
        double x;
        double y;
    };
    // `move` moves the pointer and tells the window, and `follow` only moves it. Both by
    // so many pixels.
    XPointer(wl_event_loop*, wlr_seat*, char const* display, std::function<void(Place by, std::uint32_t time)> move, std::function<void(Place by)> follow);
    ~XPointer();
    XPointer(XPointer const&) = delete;
    XPointer& operator=(XPointer const&) = delete;

    // A move that hasn't been made yet. True if this makes it later.
    bool Hold(Place by, std::uint32_t time);
    void Moved(); // the window has been told of a move
    // Whether a program has put the pointer back, and how far it still has to go
    bool IsHeld() const { return m_isHeld; }
    Place Rest() const;
    void Finish(); // before a button changes: what is still waiting

private:
    std::uint32_t Window() const; // of X11 with a held button, or 0
    void Ask();
    void Answered();
    void Begin(std::uint32_t window);
    void MakeMoves();
    void Read();

    wlr_seat* m_seat;
    std::function<void(Place, std::uint32_t)> m_move;
    std::function<void(Place)> m_follow;
    xcb_connection_t* m_connection { nullptr };
    wl_event_source* m_source { nullptr };
    wl_event_source* m_timer;
    unsigned m_question { 0 }; // its number, or 0 if there is none
    std::uint32_t m_window { 0 };
    Place m_told {}; // what the window knows, as X rounds it
    struct Move {
        Place by;
        std::uint32_t time;
    };
    std::vector<Move> m_waiting;
    int m_quiet { 0 };
    bool m_isHeld { false }; // a program has put it back during this drag
    bool m_hasMoved { false }; // since the question
    int m_attempts { 0 };
    std::chrono::steady_clock::time_point m_lastAnswer; // when nothing had moved meanwhile
    std::optional<Place> m_suspected; // where it seems to be. The same again is no accident.
};

}
