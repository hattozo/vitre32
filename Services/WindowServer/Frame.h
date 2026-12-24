// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TextRenderer.h"
#include "Wlr.h"

#include <LibSereneTheme/BevelPainter.h>

#include <array>

namespace Serene {

// The titlebar and borders around a window's content. Its origin is the
// content's top-left corner, so most of it lies at negative coordinates.
class Frame {
public:
    enum class Button { Close, Maximize, Minimize }; // from right to left
    static constexpr int ButtonCount = 3;

    struct Look {
        int width { 0 }; // of the content
        int height { 0 };
        std::string title;
        WindowState state { WindowState::Inactive };
        bool maximized { false }; // no borders, and a Restore button
        int hovered { -1 };       // a Button, or -1
        int pressed { -1 };
        bool operator==(Look const&) const = default;
    };

    struct Insets {
        int left { 0 };
        int top { 0 };
        int right { 0 };
        int bottom { 0 };
    };

    struct Hit {
        enum class Part { None, Title, Icon, Button, Edge } part { Part::None };
        int button { -1 };
        std::uint32_t edges { WLR_EDGE_NONE };
    };

    Frame(wlr_scene_tree* parent, SceneOwner* owner);
    ~Frame();
    Frame(Frame const&) = delete;
    Frame& operator=(Frame const&) = delete;

    static Insets InsetsFor(Theme const&, bool maximized);

    void Update(Look const&, Theme const&, TextRenderer const&, bool force = false);
    Hit HitTest(double x, double y) const;

private:
    void DrawAll(Canvas&, Theme const&) const;

    wlr_scene_tree* m_tree;
    std::array<wlr_scene_buffer*, 4> m_strips {}; // top, left, right, bottom
    Look m_look;
    WindowLayout m_layout;
    int m_titleWidth { 0 };
};

}
