// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>

struct xcb_connection_t;

namespace Vitre {

// Programs of X11 can keep the pointer within a window (XGrabPointer), as Wine does for
// ClipCursor: editors of 3D scenes such as Roblox Studio keep it at a single point while one
// turns the camera. Xwayland only tells the compositor to keep it within the whole window of
// the program, so the pointer that is seen would go on while that of X stays.
//
// The extension RECORD tells of these requests (and of nothing else, as it could also tell
// what is typed), and X where that window is.
class XConfinement {
public:
    XConfinement(wl_event_loop*, char const* display, std::function<void()> changed);
    ~XConfinement();
    XConfinement(XConfinement const&) = delete;
    XConfinement& operator=(XConfinement const&) = delete;

    // On the whole screen of X, or nothing if the pointer is free
    std::optional<wlr_box> const& Area() const { return m_area; }
    // X only passes on what RECORD has once it has something to say to anyone, which can take
    // a while after the pointer was set free. Any question makes it do so.
    void Hurry();

private:
    void Read();
    void ReadRequests();
    void Ask(std::uint32_t window);
    void Free();
    static void Close(xcb_connection_t*&, wl_event_source*&);

    std::function<void()> m_changed;
    xcb_connection_t* m_connection { nullptr };
    wl_event_source* m_source { nullptr };
    // The one that hears of requests, which can do nothing else meanwhile
    xcb_connection_t* m_recorder { nullptr };
    wl_event_source* m_recorderSource { nullptr };
    unsigned m_recording { 0 };
    std::uint32_t m_root { 0 };
    std::uint32_t m_window { 0 }; // that the pointer has to stay in
    unsigned m_size { 0 };        // the numbers of both questions about it
    unsigned m_place { 0 };
    std::optional<wlr_box> m_area;
    std::chrono::steady_clock::time_point m_lastHurry;
};

}
