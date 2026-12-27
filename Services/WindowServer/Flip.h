// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Perspective.h"
#include "SceneRenderer.h"
#include "Switcher.h"

#include <LibVitreTheme/Canvas.h>

#include <chrono>

namespace Vitre {

class Server;

// The window for Alt+Tab with glass, called Flip in Windows Vista: live pictures
// of all windows with their icons, and the desktop at the end.
class Flip final : public Switcher {
public:
    // The windows with the most recently used one first. Not empty. The last may
    // be null, for the desktop.
    Flip(Server&, std::vector<Toplevel*>, wlr_box const& screen, wlr_box const& usable);
    ~Flip() override;

    std::uint32_t Modifier() const override { return WLR_MODIFIER_ALT; }
    void Move(int direction) override;
    Toplevel* Selected() const override { return m_windows[std::size_t(m_selected)]; }
    bool Remove(Toplevel*) override;
    bool TakesClicks() const override { return true; }
    bool SelectAt(double x, double y) override;

private:
    void Arrange();
    void Draw(); // all but the pictures
    void Refresh();
    void ShowSelected(); // in its place, while all others are glass
    Rect CellOf(int index) const; // of the picture, within the window
    int Columns() const;

    Server& m_server;
    std::vector<Toplevel*> m_windows;
    wlr_box m_screen;
    wlr_box m_usable;
    int m_selected { 0 };
    wlr_scene_tree* m_tree;
    std::unique_ptr<GlassNode> m_glass;
    wlr_scene_buffer* m_below;
    std::vector<Rect> m_places; // of the pictures
    std::vector<std::unique_ptr<PictureNode>> m_pictures;
    wlr_scene_buffer* m_icons;
    Rect m_size;
    std::chrono::steady_clock::time_point const m_since { std::chrono::steady_clock::now() };
    bool m_isPeeking { false };
    wl_event_source* m_timer;
};

// Flip 3D: the windows stand in line in space, and Tab brings the next one to the
// front. The windows themselves are hidden for that time.
class Flip3D final : public Switcher {
public:
    Flip3D(Server&, std::vector<Toplevel*> const&, wlr_box const& screen, wlr_box const& usable);
    ~Flip3D() override;

    std::uint32_t Modifier() const override { return WLR_MODIFIER_LOGO; }
    void Move(int direction) override;
    Toplevel* Selected() const override { return m_entries.front().window; }
    bool Remove(Toplevel*) override;
    bool TakesClicks() const override { return true; }
    bool SelectAt(double x, double y) override;
    void Advance() override
    {
        if (!m_isResting)
            Show();
    }
    bool Leave() override;
    bool IsDone() const override;

private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        Toplevel* window;
        std::shared_ptr<Picture> picture;
        std::unique_ptr<PictureNode> node;
        // The one that goes around the end of the line is seen at both ends for a
        // moment.
        std::unique_ptr<PictureNode> ghost;
        double ghostFrom { 0 };
        double ghostTo { 0 };
        double from { 0 }; // its place in the line at the last step, and now
        double to { 0 };
        bool fades { false };       // into the line
        bool isMinimized { false }; // so there is no place that it comes from
        wlr_box frame {};
        Quad quad {}; // as last shown
    };
    double Opened(Clock::time_point) const; // from 0 to 1
    double Stepped(Clock::time_point) const;
    void Sort(); // from the back
    void HideWindows(bool);
    void Show();

    Server& m_server;
    wlr_box m_screen;
    wlr_scene_tree* m_tree;
    std::vector<wlr_scene_rect*> m_shades; // one for each screen
    std::vector<Entry> m_entries;          // the front comes first
    std::vector<wlr_scene_node*> m_hidden;
    std::optional<Clock::time_point> m_begin;
    double m_openedAtBegin { 0 };
    std::optional<Clock::time_point> m_step;
    bool m_isStepping { false };
    bool m_isResting { false }; // each picture would bring the next one
    bool m_isLeaving { false };
    bool m_leavesToDesktop { false };
    wl_event_source* m_timer;
};

}
