// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SceneRenderer.h"

#include <LibVitreTheme/Canvas.h>

#include <chrono>

namespace Vitre {

class Server;
class Toplevel;

// A clear sheet of glass, which Windows 7 shows in the place of a window, or where
// one would go. Nothing behind it is blurred, unlike other glass.
class GlassSheet {
public:
    enum class Kind { Peek, Snap };
    GlassSheet(Server&, wlr_scene_tree* parent, Kind);
    ~GlassSheet();
    GlassSheet(GlassSheet const&) = delete;
    GlassSheet& operator=(GlassSheet const&) = delete;

    void Update(wlr_box const& frame, double opacity);
    wlr_scene_node* Node() const { return m_tree ? &m_tree->node : nullptr; }

private:
    Server& m_server;
    Kind m_kind;
    wlr_scene_tree* m_tree;
    std::unique_ptr<GlassNode> m_glass;
    // The shadow and the outline: corners and sides, row by row without the middle
    std::array<wlr_scene_buffer*, 8> m_edges {};
    WlListener m_destroy;
};

// Aero Peek: all windows turn to glass, so that the desktop is seen, or the one
// window of which the pointer is over the picture above the taskbar.
class Peek {
public:
    explicit Peek(Server&);
    ~Peek();
    Peek(Peek const&) = delete;
    Peek& operator=(Peek const&) = delete;

    void Show(Toplevel* only, bool isCycling = false); // null for the desktop
    void Hide();
    void Forget(Toplevel const&);
    void Clear(); // at once
    bool IsShown() const { return m_isShown; }
    void Advance(); // before each picture of the screen

private:
    struct Covered;
    struct Front;
    void Arrange(Toplevel* only);
    Server& m_server;
    std::vector<std::unique_ptr<Covered>> m_windows;
    std::vector<std::unique_ptr<Front>> m_fronts;
    Toplevel const* m_only { nullptr };
    bool m_isShown { false };
    std::chrono::steady_clock::time_point m_last {};
    wl_event_source* m_timer;
};

// Aero Snap: where a window goes if the user lets go of it at the edge of the screen
class SnapPreview {
public:
    explicit SnapPreview(Server&);
    ~SnapPreview();
    // `below` is the window, which stays above the glass. An empty box takes the
    // sheet back to it. The sheet grows from the pointer.
    void MoveTo(wlr_box const& target, Toplevel const& below, int pointerX, int pointerY);
    void Clear();
    void Advance();

private:
    Server& m_server;
    std::unique_ptr<GlassSheet> m_sheet;
    wlr_box m_from {}; // where the sheet began to move
    wlr_box m_now {};
    wlr_box m_target {}; // half of the screen, or all of it
    wlr_box Goal() const; // of the sheet
    void DrawRipple(double progress);

    // A light that spreads from the pointer as it touches the edge
    wlr_scene_buffer* m_ripple { nullptr };
    WlListener m_rippleDestroy;
    int m_pointerX { 0 };
    int m_pointerY { 0 };
    double m_progress { 0 };
    bool m_leaves { false };
    std::chrono::steady_clock::time_point m_last {};
    wl_event_source* m_timer;
};

}
