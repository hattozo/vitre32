// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TextRenderer.h"
#include "WindowIcons.h"
#include "Wlr.h"

#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreTheme/StylePainter.h>

#include <array>

namespace Vitre {

class GlassNode;
class Server;

// The titlebar and borders around a window's content. Its origin is the
// content's top-left corner, so most of it lies at negative coordinates.
class Frame {
public:
    enum class Button { Close, Maximize, Minimize }; // from right to left

    struct Look {
        int width { 0 }; // of the content
        int height { 0 };
        std::string title;
        WindowIcons::Pixels const* icon { nullptr }; // null for a generic one
        WindowState state { WindowState::Inactive };
        bool canMinimize { true };
        bool keepsIcon { false }; // although it can only be closed
        bool canMaximize { true };
        bool resizable { true }; // fixed sizes have a thinner border
        bool maximized { false }; // no borders, and a Restore button
        int hovered { -1 };       // a Button, or -1
        int pressed { -1 };
        bool glass { false }; // of Windows Vista
        // How far the glass goes on into the content. Without a title and an icon
        // then, as that is also seen there.
        int glassTop { 0 };
        bool showsTitle { false }; // but some want it all the same
        int glassBottom { 0 }; // the same from below, which changes nothing at the title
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

    Frame(Server&, wlr_scene_tree* parent, SceneOwner* owner);
    ~Frame();
    Frame(Frame const&) = delete;
    Frame& operator=(Frame const&) = delete;

    static Insets InsetsFor(Theme const&, bool maximized, bool resizable);

    void Update(Look const&, Theme const&, TextRenderer const&, bool force = false);
    Hit HitTest(double x, double y) const;

private:
    std::vector<Button> Buttons() const;
    bool IsEnabled(Button) const;
    // Dialogs have none.
    // On glass, a window whose icon nobody knows has its title further to the left.
    bool HasIcon() const { return (m_look.canMinimize || m_look.canMaximize || m_look.keepsIcon) && (m_look.glassTop == 0 || m_look.showsTitle) && (m_look.icon || !m_look.glass); }
    void DrawAll(Canvas&, Theme const&) const;
    void DrawTop(Theme const&, TextRenderer const&);
    void DrawGlassButtons(Canvas&, Theme const&) const;
    // The light goes beyond the frame, and lies between that and the buttons.
    void DrawLights(Canvas&, Theme const&) const;
    void DrawLightsOutside(Theme const&);
    void DrawGlassShadow(Theme const&);
    void UpdateGlass(Theme const&, bool force);
    // Buttons change their look slowly in Windows Vista.
    bool Fades() const;
    void Advance();
    ButtonState StateOf(std::size_t button) const;
    std::array<Rect, 4> Strips() const;

    Server& m_server;
    wlr_scene_tree* m_tree;
    std::unique_ptr<GlassNode> m_glass;
    std::array<wlr_scene_buffer*, 4> m_shadow {}; // of glass: top, bottom, left, right
    wlr_scene_buffer* m_lights { nullptr };       // of the buttons, beyond the frame
    std::array<wlr_scene_buffer*, 4> m_strips {}; // top, left, right, bottom
    Look m_look;
    std::array<double, 3> m_hover {}; // how far each button has come, from 0 to 1
    wl_event_source* m_timer { nullptr };
    std::int64_t m_lastTick { 0 };
    WindowLayout m_layout;
};

}
