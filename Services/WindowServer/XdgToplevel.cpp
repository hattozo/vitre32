// SPDX-License-Identifier: BSD-2-Clause
#include "XdgToplevel.h"

#include "Input.h"
#include "Output.h"

#include <algorithm>

namespace Vitre {

XdgToplevel::XdgToplevel(Server& server, wlr_xdg_toplevel* toplevel)
    : Toplevel(server)
    , m_toplevel(toplevel)
{
    Surface()->data = PopupTree(); // the parent for popups
    wlr_scene_xdg_surface_create(Tree(), toplevel->base);

    auto& surface = Surface()->events;
    m_commit.Connect(surface.commit, [this](void*) {
        if (m_toplevel->base->initial_commit)
            FirstCommit();
        else
            Committed();
        if (m_lastDecoration) {
            m_lastDecoration.reset();
            DecorationChanged();
        }
    });
    m_pingTimeout.Connect(m_toplevel->base->events.ping_timeout, [this](void*) { PingTimedOut(); });
    m_map.Connect(surface.map, [this](void*) { Mapped(); });
    m_unmap.Connect(surface.unmap, [this](void*) { Unmapped(); });

    auto& events = toplevel->events;
    m_destroy.Connect(events.destroy, [this](void*) { GetServer().RemoveToplevel(this); });
    // Before the first commit, these only matter once that arrives.
    m_requestMaximize.Connect(events.request_maximize, [this](void*) {
        if (IsReady())
            RequestedMaximized(m_toplevel->requested.maximized);
    });
    m_requestFullscreen.Connect(events.request_fullscreen, [this](void*) {
        if (IsReady())
            RequestedFullscreen(m_toplevel->requested.fullscreen);
    });
    m_requestMinimize.Connect(events.request_minimize, [this](void*) { SetMinimized(m_toplevel->requested.minimized); });
    m_requestMove.Connect(events.request_move, [this](void*) { GetServer().GetInput().ClientRequestedMove(*this); });
    m_requestResize.Connect(events.request_resize, [this](void* data) {
        GetServer().GetInput().ClientRequestedResize(*this, static_cast<wlr_xdg_toplevel_resize_event*>(data)->edges);
    });
    m_requestMenu.Connect(events.request_show_window_menu, [this](void* data) {
        auto const* event = static_cast<wlr_xdg_toplevel_show_window_menu_event*>(data);
        GetServer().ShowWindowMenu(*this, X() + event->x, Y() + event->y);
    });
    m_setTitle.Connect(events.set_title, [this](void*) { TitleChanged(); });
    m_setParent.Connect(events.set_parent, [this](void*) {
        if (IsMapped()) {
            RefreshFrame();
            GetServer().UpdateLayers();
        }
    });
    m_setAppId.Connect(events.set_app_id, [this](void*) { AppIdChanged(); });
}

XdgToplevel::~XdgToplevel() { Surface()->data = nullptr; }

Toplevel const* XdgToplevel::Parent() const
{
    return m_toplevel->parent ? GetServer().ToplevelFor(m_toplevel->parent->base->surface) : nullptr;
}

void XdgToplevel::FirstCommit()
{
    wlr_xdg_toplevel_set_wm_capabilities(m_toplevel,
        WLR_XDG_TOPLEVEL_WM_CAPABILITIES_WINDOW_MENU | WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE
            | WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN | WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE);
    ApplyDecorationMode();
    if (auto const* output = CurrentOutput()) {
        auto const usable = output->UsableArea();
        auto const insets = Insets();
        wlr_xdg_toplevel_set_bounds(m_toplevel, std::max(1, usable.width - insets.left - insets.right),
            std::max(1, usable.height - insets.top - insets.bottom));
    }
    RequestSize(0, 0);
    if (m_toplevel->requested.fullscreen)
        RequestedFullscreen(true);
    else if (m_toplevel->requested.maximized)
        RequestedMaximized(true);
}

bool XdgToplevel::HasReached(std::uint32_t serial) const
{
    return std::int32_t(m_toplevel->base->current.configure_serial - serial) >= 0;
}

void XdgToplevel::SendPlacement()
{
    auto const placement = GetPlacement();
    wlr_xdg_toplevel_set_maximized(m_toplevel, placement == Placement::Maximized);
    wlr_xdg_toplevel_set_fullscreen(m_toplevel, placement == Placement::Fullscreen);
    std::uint32_t tiled = WLR_EDGE_NONE;
    if (placement == Placement::LeftHalf)
        tiled = WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT;
    else if (placement == Placement::RightHalf)
        tiled = WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT;
    wlr_xdg_toplevel_set_tiled(m_toplevel, tiled);
}

Toplevel::Limits XdgToplevel::SizeLimits() const
{
    auto const& state = m_toplevel->current;
    return { state.min_width, state.min_height, state.max_width, state.max_height };
}

void XdgToplevel::SetDecoration(wlr_xdg_toplevel_decoration_v1* decoration)
{
    m_decoration = decoration;
    m_lastDecoration.reset();
    m_decorationRequest.Connect(decoration->events.request_mode, [this](void*) {
        ApplyDecorationMode();
        DecorationChanged();
    });
    m_decorationDestroy.Connect(decoration->events.destroy, [this](void*) {
        m_decorationRequest.Disconnect();
        m_decorationDestroy.Disconnect();
        m_lastDecoration = IsDecorated();
        m_decoration = nullptr;
    });
    ApplyDecorationMode();
    DecorationChanged();
}

// Windows have a frame unless they ask for none, because they draw their own or
// are meant to have none.
bool XdgToplevel::IsDecorated() const
{
    if (m_decoration)
        return m_decoration->requested_mode != WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
    return m_lastDecoration.value_or(m_legacyDecoration);
}

void XdgToplevel::ApplyDecorationMode()
{
    if (m_decoration && IsReady()) {
        wlr_xdg_toplevel_decoration_v1_set_mode(m_decoration,
            IsDecorated() ? WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE : WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
}

void XdgToplevel::SetHasLegacyDecoration(bool value)
{
    m_legacyDecoration = value;
    DecorationChanged();
}

}
