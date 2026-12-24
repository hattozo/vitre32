// SPDX-License-Identifier: BSD-2-Clause
#include "Toplevel.h"

#include "Input.h"
#include "Output.h"

#include <algorithm>

namespace Serene {

static constexpr int s_minimumWidth = 100;
static constexpr int s_minimumHeight = 20;

Toplevel::Toplevel(Server& server)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Windows)))
    , m_workspace(server.CurrentWorkspace())
{
    m_tree->node.data = this;
    wlr_scene_node_set_enabled(&m_tree->node, false);
}

Toplevel::~Toplevel()
{
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_destroy(m_foreign);
    m_frame.reset();
    m_shadow.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

wlr_box Toplevel::Geometry() const
{
    auto const geometry = SurfaceGeometry();
    return { m_x, m_y, geometry.width, geometry.height };
}

void Toplevel::TitleChanged()
{
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_title(m_foreign, Title().c_str());
    RefreshFrame();
}

void Toplevel::AppIdChanged()
{
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_app_id(m_foreign, AppId().c_str());
}

void Toplevel::RequestedMaximized(bool maximized) { SetPlacement(maximized ? Placement::Maximized : Placement::Floating); }

void Toplevel::RequestedFullscreen(bool fullscreen)
{
    if (fullscreen)
        SetPlacement(Placement::Fullscreen);
    else if (m_placement == Placement::Fullscreen)
        SetPlacement(m_beforeFullscreen);
    else
        Acknowledge();
}

Frame::Insets Toplevel::Insets() const
{
    if (!HasFrame())
        return {};
    return Frame::InsetsFor(m_server.CurrentTheme(), m_placement == Placement::Maximized);
}

Output* Toplevel::CurrentOutput() const
{
    if (m_mapped) {
        auto const box = Geometry();
        if (auto* output = m_server.OutputAt(box.x + box.width / 2, box.y + box.height / 2))
            return output;
    }
    return m_server.OutputUnderCursor();
}

void Toplevel::Committed()
{
    if (!m_mapped)
        return;

    if (m_resizeEdges) {
        auto const box = Geometry();
        MoveTo(m_resizeEdges & WLR_EDGE_LEFT ? m_anchorRight - box.width : m_x,
            m_resizeEdges & WLR_EDGE_TOP ? m_anchorBottom - box.height : m_y);
        // After the grab, wait for the client to catch up with the last size.
        if (!m_resizing && HasReached(m_resizeSerial))
            m_resizeEdges = WLR_EDGE_NONE;
    }
    RefreshFrame();
}

void Toplevel::Mapped()
{
    m_mapped = true;
    m_workspace = m_server.CurrentWorkspace();

    if (IsInTaskbar())
        CreateForeignHandle();

    if (m_placement == Placement::Floating)
        CenterOnOutput();
    else
        ApplyPlacement();
    UpdateVisibility();
    RefreshFrame(true);
    m_server.Focus(this);
}

void Toplevel::CreateForeignHandle()
{
    m_foreign = wlr_foreign_toplevel_handle_v1_create(m_server.ForeignToplevels());
    wlr_foreign_toplevel_handle_v1_set_title(m_foreign, Title().c_str());
    wlr_foreign_toplevel_handle_v1_set_app_id(m_foreign, AppId().c_str());
    if (auto const* output = CurrentOutput())
        wlr_foreign_toplevel_handle_v1_output_enter(m_foreign, output->Handle());
    m_foreignMaximize.Connect(m_foreign->events.request_maximize, [this](void* data) {
        SetPlacement(static_cast<wlr_foreign_toplevel_handle_v1_maximized_event*>(data)->maximized ? Placement::Maximized : Placement::Floating);
    });
    m_foreignMinimize.Connect(m_foreign->events.request_minimize, [this](void* data) {
        SetMinimized(static_cast<wlr_foreign_toplevel_handle_v1_minimized_event*>(data)->minimized);
    });
    m_foreignActivate.Connect(m_foreign->events.request_activate, [this](void*) { m_server.Focus(this); });
    m_foreignFullscreen.Connect(m_foreign->events.request_fullscreen, [this](void* data) {
        RequestedFullscreen(static_cast<wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data)->fullscreen);
    });
    m_foreignClose.Connect(m_foreign->events.request_close, [this](void*) { Close(); });
}

void Toplevel::Unmapped()
{
    m_mapped = false;
    m_minimized = false;
    m_placement = Placement::Floating;
    m_floating = {};
    m_server.GetInput().Forget(this);
    for (auto* listener : { &m_foreignMaximize, &m_foreignMinimize, &m_foreignActivate, &m_foreignFullscreen, &m_foreignClose })
        listener->Disconnect();
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_destroy(m_foreign);
    m_foreign = nullptr;
    UpdateVisibility();
    if (m_server.FocusedToplevel() == this)
        m_server.FocusMostRecent();
}

void Toplevel::CenterOnOutput()
{
    auto const* output = m_server.OutputUnderCursor();
    if (!output)
        return;
    auto const insets = Insets();
    auto const box = Geometry();
    auto area = output->UsableArea();

    // Dialogs are centered on their window.
    if (auto const* parent = Parent(); parent && parent->m_mapped)
        area = parent->Geometry();

    int const width = box.width + insets.left + insets.right;
    int const height = box.height + insets.top + insets.bottom;
    int x = area.x + (area.width - width) / 2;
    int y = area.y + (area.height - height) / 2;
    // Don't cover another window's titlebar completely.
    int const step = insets.top ? insets.top : 24;
    auto const taken = [&] {
        return std::any_of(m_server.Toplevels().begin(), m_server.Toplevels().end(), [&](auto const& other) {
            return other.get() != this && other->IsVisible() && other->m_x == x + insets.left && other->m_y == y + insets.top;
        });
    };
    for (int i = 0; i < 10 && taken(); ++i) {
        x += step;
        y += step;
    }
    // The titlebar must be reachable even if the window is too large.
    auto const usable = output->UsableArea();
    MoveTo(std::max(x, usable.x) + insets.left, std::max(y, usable.y) + insets.top);
}

void Toplevel::MoveTo(int x, int y)
{
    m_x = x;
    m_y = y;
    wlr_scene_node_set_position(&m_tree->node, x, y);
    SendPosition();
}

void Toplevel::SetPlacement(Placement placement)
{
    if (placement == m_placement) {
        // The protocol wants an answer to every request.
        Acknowledge();
        return;
    }
    if (m_mapped && m_placement == Placement::Floating)
        m_floating = Geometry();
    if (placement == Placement::Fullscreen)
        m_beforeFullscreen = m_placement;
    m_resizeEdges = WLR_EDGE_NONE;
    m_placement = placement;

    wlr_scene_node_reparent(&m_tree->node, m_server.LayerTree(placement == Placement::Fullscreen ? Layer::Fullscreen : Layer::Windows));
    if (m_foreign) {
        wlr_foreign_toplevel_handle_v1_set_maximized(m_foreign, placement == Placement::Maximized);
        wlr_foreign_toplevel_handle_v1_set_fullscreen(m_foreign, placement == Placement::Fullscreen);
    }
    ApplyPlacement();
    RefreshFrame();
}

void Toplevel::ApplyPlacement()
{
    if (!IsReady())
        return;
    SendPlacement();

    if (m_placement == Placement::Floating) {
        if (!wlr_box_empty(&m_floating)) {
            MoveTo(m_floating.x, m_floating.y);
            RequestSize(m_floating.width, m_floating.height);
        } else {
            RequestSize(0, 0);
            CenterOnOutput();
        }
        return;
    }

    auto const* output = CurrentOutput();
    if (!output)
        return;
    auto area = m_placement == Placement::Fullscreen ? output->Area() : output->UsableArea();
    if (m_placement == Placement::RightHalf)
        area.x += area.width / 2;
    if (m_placement == Placement::LeftHalf || m_placement == Placement::RightHalf)
        area.width /= 2;
    auto const insets = Insets();
    MoveTo(area.x + insets.left, area.y + insets.top);
    RequestSize(std::max(1, area.width - insets.left - insets.right),
        std::max(1, area.height - insets.top - insets.bottom));
}

void Toplevel::OutputArranged()
{
    if (!m_mapped)
        return;
    if (m_placement != Placement::Floating) {
        ApplyPlacement();
        return;
    }
    // Bring back a window whose output went away.
    auto const box = Geometry();
    if (!m_server.OutputAt(box.x + box.width / 2, box.y - 1) && !m_server.OutputAt(box.x, box.y) && !m_server.OutputAt(box.x + box.width, box.y))
        CenterOnOutput();
}

void Toplevel::SetMinimized(bool minimized)
{
    if (!m_mapped || m_minimized == minimized)
        return;
    m_minimized = minimized;
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_minimized(m_foreign, minimized);
    UpdateVisibility();
    if (!minimized) {
        m_server.Focus(this);
    } else {
        m_server.GetInput().Forget(this);
        if (m_server.FocusedToplevel() == this)
            m_server.FocusMostRecent();
    }
}

void Toplevel::SetWorkspace(int workspace)
{
    if (workspace < 0 || workspace >= m_server.WorkspaceCount() || workspace == m_workspace)
        return;
    m_workspace = workspace;
    UpdateVisibility();
    if (!IsVisible()) {
        m_server.GetInput().Forget(this);
        if (m_server.FocusedToplevel() == this)
            m_server.FocusMostRecent();
    }
}

void Toplevel::UpdateVisibility()
{
    wlr_scene_node_set_enabled(&m_tree->node, IsVisible());
    if (m_mapped)
        SendVisible(IsVisible());
}

void Toplevel::Raise()
{
    wlr_scene_node_raise_to_top(&m_tree->node);
    // Its dialogs stay above it.
    for (auto const& other : m_server.Toplevels()) {
        if (other->Parent() == this)
            other->Raise();
    }
}

void Toplevel::SetActivated(bool activated)
{
    m_activated = activated;
    if (IsReady())
        SendActivated(activated);
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_activated(m_foreign, activated);
    RefreshFrame();
}

void Toplevel::RefreshFrame(bool force)
{
    if (!m_mapped)
        return;
    UpdateShadow();
    if (!HasFrame()) {
        m_frame.reset();
        return;
    }
    if (!m_frame) {
        m_frame = std::make_unique<Frame>(m_tree, this);
        force = true;
    }
    auto const box = Geometry();
    Frame::Look look;
    look.width = box.width;
    look.height = box.height;
    look.title = Title();
    look.state = m_grabbed ? WindowState::Moving : m_activated ? WindowState::Active : WindowState::Inactive;
    look.maximized = m_placement == Placement::Maximized;
    look.hovered = m_hoveredButton;
    look.pressed = m_pressedButton;
    m_frame->Update(look, m_server.CurrentTheme(), m_server.TitleText(), force);
}

void Toplevel::UpdateShadow()
{
    // Clients that draw their own frame also draw their own shadow.
    if (!m_server.Shadows() || !HasFrame() || m_placement == Placement::Maximized) {
        m_shadow.reset();
        return;
    }
    if (!m_shadow)
        m_shadow = std::make_unique<Shadow>(m_tree);
    auto const box = Geometry();
    auto const insets = Insets();
    m_shadow->Update(*m_server.Shadows(),
        { -insets.left, -insets.top, box.width + insets.left + insets.right, box.height + insets.top + insets.bottom }, m_activated);
}

Frame::Hit Toplevel::HitTest(double x, double y) const
{
    return m_frame ? m_frame->HitTest(x - m_x, y - m_y) : Frame::Hit {};
}

void Toplevel::SetButtons(int hovered, int pressed)
{
    m_hoveredButton = hovered;
    m_pressedButton = pressed;
    RefreshFrame();
}

void Toplevel::SetGrabbed(bool grabbed)
{
    m_grabbed = grabbed;
    RefreshFrame();
}

void Toplevel::BeginResize(std::uint32_t edges)
{
    auto const box = Geometry();
    m_anchorRight = box.x + box.width;
    m_anchorBottom = box.y + box.height;
    m_resizeEdges = edges;
    m_resizing = true;
    m_placement = Placement::Floating;
    SendPlacement();
    SendResizing(true);
    SetGrabbed(true);
}

void Toplevel::ResizeTo(int width, int height)
{
    auto const limits = SizeLimits();
    width = std::max({ width, limits.minWidth, s_minimumWidth });
    height = std::max({ height, limits.minHeight, s_minimumHeight });
    if (limits.maxWidth > 0)
        width = std::min(width, limits.maxWidth);
    if (limits.maxHeight > 0)
        height = std::min(height, limits.maxHeight);
    m_resizeSerial = RequestSize(width, height);
}

void Toplevel::EndGrab()
{
    if (m_resizing)
        m_resizeSerial = SendResizing(false);
    m_resizing = false;
    SetGrabbed(false);
}

}
