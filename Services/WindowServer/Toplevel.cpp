// SPDX-License-Identifier: BSD-2-Clause
#include "Toplevel.h"

#include "Input.h"
#include "Output.h"
#include "ShellProtocol.h"
#include "WindowMotion.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace Vitre {

static constexpr char const* s_hangQuestion = "org.vitre32.NotResponding";

static constexpr int s_minimumWidth = 100;
static constexpr int s_minimumHeight = 20;

Toplevel::Toplevel(Server& server)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Windows)))
    , m_workspace(server.CurrentWorkspace())
{
    m_tree->node.data = this;
    wlr_scene_node_set_enabled(&m_tree->node, false);
    m_popups = wlr_scene_tree_create(server.LayerTree(Layer::Menu));
    m_popups->node.data = this;
}

Toplevel::~Toplevel()
{
    m_server.Motions().Forget(*this);
    if (m_hangTimer)
        wl_event_source_remove(m_hangTimer);
    DestroyForeignHandle();
    m_geometryLabel.reset();
    m_frame.reset();
    m_shadow.reset();
    m_testGlass.reset();
    wlr_scene_node_destroy(&m_popups->node);
    wlr_scene_node_destroy(&m_tree->node);
}

wlr_box Toplevel::Geometry() const
{
    auto const geometry = SurfaceGeometry();
    return { m_x, m_y, geometry.width, geometry.height };
}

wlr_box Toplevel::FrameBox() const { return { m_x + m_lastFrame.x, m_y + m_lastFrame.y, m_lastFrame.width, m_lastFrame.height }; }

wlr_box Toplevel::PictureArea() const
{
    auto area = m_lastFrame;
    if (m_placement == Placement::Maximized)
        return area;
    using namespace GlassFrame;
    area.x -= ShadowLeft;
    area.y -= ShadowTop;
    area.width += ShadowLeft + ShadowRight;
    area.height += ShadowTop + ShadowBottom;
    return area;
}

void Toplevel::TitleChanged()
{
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_title(m_foreign, ShownTitle().c_str());
    UpdateCapturable();
    RefreshFrame();
}

void Toplevel::AppIdChanged()
{
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_app_id(m_foreign, AppId().c_str());
    UpdateCapturable();
    if (m_mapped)
        RefreshFrame();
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
    return Frame::InsetsFor(m_server.CurrentTheme(), m_placement == Placement::Maximized, IsResizable());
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
    if (m_captureTree) {
        auto const geometry = SurfaceGeometry();
        wlr_scene_subsurface_tree_set_clip(&m_captureTree->node, &geometry);
    }
    if (m_grabbed && !m_resizing)
        m_server.GetInput().MovedWindowCommitted(*this);
    RefreshFrame();
}

void Toplevel::Mapped()
{
    m_mapped = true;
    m_workspace = m_server.CurrentWorkspace();
    if (CanMinimize())
        Sound::Play("Open");

    if (IsInTaskbar() && !m_inCorner && AppId() != s_hangQuestion)
        CreateForeignHandle();

    if (m_placement == Placement::Floating)
        CenterOnOutput();
    else
        ApplyPlacement();
    UpdateVisibility();
    RefreshFrame(true);
    m_server.Focus(this);
    if (HasMotion())
        m_server.Motions().Open(*this);
}

void Toplevel::CreateForeignHandle()
{
    m_foreign = wlr_foreign_toplevel_handle_v1_create(m_server.ForeignToplevels());
    // wlroots puts it first, so that a taskbar that starts later would have all
    // windows in reverse order.
    wl_list_remove(&m_foreign->link);
    wl_list_insert(m_server.ForeignToplevels()->toplevels.prev, &m_foreign->link);
    wlr_foreign_toplevel_handle_v1_set_title(m_foreign, ShownTitle().c_str());
    wlr_foreign_toplevel_handle_v1_set_app_id(m_foreign, AppId().c_str());
    if (auto const* output = CurrentOutput())
        wlr_foreign_toplevel_handle_v1_output_enter(m_foreign, output->Handle());
    m_foreignMaximize.Connect(m_foreign->events.request_maximize, [this](void* data) {
        SetPlacement(static_cast<wlr_foreign_toplevel_handle_v1_maximized_event*>(data)->maximized ? Placement::Maximized : Placement::Floating);
    });
    m_foreignMinimize.Connect(m_foreign->events.request_minimize, [this](void* data) {
        SetMinimized(static_cast<wlr_foreign_toplevel_handle_v1_minimized_event*>(data)->minimized);
    });
    m_foreignRectangle.Connect(m_foreign->events.set_rectangle, [this](void* data) {
        auto const* event = static_cast<wlr_foreign_toplevel_handle_v1_set_rectangle_event*>(data);
        // Relative to the taskbar's surface.
        auto* tree = static_cast<wlr_scene_tree*>(event->surface->data);
        int x = 0;
        int y = 0;
        if (tree && wlr_scene_node_coords(&tree->node, &x, &y))
            m_taskbarButton = { x + event->x, y + event->y, event->width, event->height };
    });
    m_foreignActivate.Connect(m_foreign->events.request_activate, [this](void*) { m_server.Focus(this); });
    m_foreignFullscreen.Connect(m_foreign->events.request_fullscreen, [this](void* data) {
        RequestedFullscreen(static_cast<wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data)->fullscreen);
    });
    m_foreignClose.Connect(m_foreign->events.request_close, [this](void*) { AskToClose(); });

    auto const title = Title();
    auto const appId = AppId();
    wlr_ext_foreign_toplevel_handle_v1_state const state { .title = title.c_str(), .app_id = appId.c_str() };
    m_capturable = wlr_ext_foreign_toplevel_handle_v1_create(m_server.CapturableToplevels(), &state);
    if (m_capturable)
        m_capturable->data = this;
}

void Toplevel::DestroyForeignHandle()
{
    for (auto* listener : { &m_foreignRectangle, &m_foreignMaximize, &m_foreignMinimize, &m_foreignActivate, &m_foreignFullscreen, &m_foreignClose })
        listener->Disconnect();
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_destroy(m_foreign);
    m_foreign = nullptr;
    if (m_capturable)
        wlr_ext_foreign_toplevel_handle_v1_destroy(m_capturable);
    m_capturable = nullptr;
    // This also ends the captures.
    if (m_captureScene)
        wlr_scene_node_destroy(&m_captureScene->tree.node);
    m_captureScene = nullptr;
}

void Toplevel::UpdateCapturable()
{
    if (!m_capturable)
        return;
    auto const title = Title();
    auto const appId = AppId();
    wlr_ext_foreign_toplevel_handle_v1_state const state { .title = title.c_str(), .app_id = appId.c_str() };
    wlr_ext_foreign_toplevel_handle_v1_update_state(m_capturable, &state);
}

wlr_ext_image_capture_source_v1* Toplevel::CaptureSource()
{
    if (!m_mapped || !Surface())
        return nullptr;
    // A scene of its own shows the window even while it is minimized or on
    // another workspace.
    if (!m_captureScene)
        m_captureScene = wlr_scene_create();
    if (!m_captureTree) {
        m_captureTree = wlr_scene_subsurface_tree_create(&m_captureScene->tree, Surface());
        auto const geometry = SurfaceGeometry();
        wlr_scene_subsurface_tree_set_clip(&m_captureTree->node, &geometry);
        m_captureTreeDestroy.Connect(m_captureTree->node.events.destroy, [this](void*) {
            m_captureTreeDestroy.Disconnect();
            m_captureTree = nullptr;
        });
    }
    if (!m_captureSource) {
        m_captureSource = wlr_ext_image_capture_source_v1_create_with_scene_node(&m_captureTree->node,
            wl_display_get_event_loop(m_server.Display()), m_server.Allocator(), m_server.Renderer());
        if (!m_captureSource)
            return nullptr;
        m_captureSourceDestroy.Connect(m_captureSource->events.destroy, [this](void*) {
            m_captureSourceDestroy.Disconnect();
            m_captureSource = nullptr;
        });
    }
    return m_captureSource;
}

void Toplevel::Unmapped()
{
    if (m_mapped && CanMinimize())
        Sound::Play("Close");
    if (IsVisible() && HasMotion())
        m_server.Motions().Close(*this);
    else
        m_server.Motions().Forget(*this);
    m_server.WindowGone(this);
    m_mapped = false;
    m_minimized = false;
    m_isLeaving = false;
    m_flyingTo.reset();
    m_onTop = false;
    UpdateLayer();
    m_grabbed = false;
    m_resizing = false;
    m_resizeEdges = WLR_EDGE_NONE;
    m_geometryLabel.reset();
    m_placement = Placement::Floating;
    m_floating = {};
    m_isWatched = false;
    SetHangs(false);
    m_server.GetInput().Forget(this);
    DestroyForeignHandle();
    UpdateVisibility();
    if (m_server.FocusedToplevel() == this)
        m_server.FocusMostRecent();
    m_server.Motions().ToFront(*this);
}

void Toplevel::CenterOnOutput()
{
    auto const* output = m_server.OutputUnderCursor();
    if (!output)
        return;
    auto const insets = Insets();
    auto const box = Geometry();
    auto area = output->UsableArea();
    if (auto const place = m_followed ? m_followed : OwnPlace(); place && !m_inCorner && !m_byTray && (m_server.OutputAt(place->first, place->second) || m_server.OutputAt(place->first + box.width - 1, place->second + box.height - 1))) {
        MoveTo(place->first, place->second);
        return;
    }

    // The question about a window that hangs lies at its upper left, as measured.
    if (auto const* hanging = m_server.Hanging(); hanging && AppId() == s_hangQuestion) {
        MoveTo(hanging->X() + insets.left + 14, hanging->Y() + insets.top + 13);
        return;
    }

    // Dialogs are centered on their window.
    if (auto const* parent = Parent(); parent && parent->m_mapped)
        area = parent->Geometry();

    int const width = box.width + insets.left + insets.right;
    int const height = box.height + insets.top + insets.bottom;
    int x = area.x + (area.width - width) / 2;
    int y = area.y + (area.height - height) / 2;
    if (m_inCorner) {
        static constexpr int gap = 5; // as Windows 2000 has it
        MoveTo(area.x + gap + insets.left, area.y + area.height - gap - height + insets.top);
        return;
    }
    if (m_byTray) {
        static constexpr int gap = 9; // of Windows 7
        MoveTo(area.x + area.width - gap - width + insets.left, area.y + area.height - gap - height + insets.top);
        return;
    }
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
    wlr_scene_node_set_position(&m_popups->node, x, y);
    UpdateGeometryLabel();
    SendPosition();
    if (m_isFollowed)
        m_server.Shell().PlaceChanged(*this);
}

void Toplevel::SetPlacement(Placement placement)
{
    if (placement == m_flyingTo) {
        Acknowledge(); // it is on its way
        return;
    }
    m_flyingTo.reset();
    if (placement == m_placement) {
        // The protocol wants an answer to every request.
        Acknowledge();
        return;
    }
    bool const maximizes = placement == Placement::Maximized && m_placement == Placement::Floating;
    bool const restores = placement == Placement::Floating && m_placement == Placement::Maximized;
    if (m_mapped && !m_minimized && IsOnCurrentWorkspace() && (maximizes || restores)) {
        Sound::Play(maximizes ? "Maximize" : "RestoreDown");
        auto to = m_floating;
        if (auto const* output = CurrentOutput(); output && maximizes) {
            auto const area = output->UsableArea();
            to = { area.x, area.y + Frame::InsetsFor(m_server.CurrentTheme(), true, IsResizable()).top, area.width, 1 };
        }
        // The window waits until its titlebar has arrived: see HasFlown(). By the
        // user's wish, that is not so since Vista, which does it at once.
        if (!XdgPaths::IsSince("Vista") && !wlr_box_empty(&to) && m_server.AnimateWindow(TitleBarOf(Geometry()), TitleBarOf(to), Title(), SmallIcon())) {
            m_flyingTo = placement;
            Acknowledge();
            return;
        }
    }
    ChangePlacement(placement);
}

void Toplevel::PullLoose()
{
    Sound::Play("RestoreDown");
    m_flyingTo.reset();
    // Not back to its old place first.
    m_floating.x = m_x;
    m_floating.y = m_y;
    ChangePlacement(Placement::Floating);
}

void Toplevel::ChangePlacement(Placement placement)
{
    if (m_mapped && m_placement == Placement::Floating)
        m_floating = Geometry();
    if (placement == Placement::Fullscreen)
        m_beforeFullscreen = m_placement;
    m_resizeEdges = WLR_EDGE_NONE;
    m_placement = placement;

    UpdateLayer();
    m_server.UpdateLayers();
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

Toplevel const* Toplevel::Root() const
{
    auto const* root = this;
    // Programs may claim anything, also circles.
    for (int i = 0; i < 16; ++i) {
        auto const* parent = root->Parent();
        if (!parent || !parent->m_mapped)
            break;
        root = parent;
    }
    return root;
}

// The windows that belong to one that is always on top must not be below it.
bool Toplevel::IsOnTop() const { return m_onTop || Root()->m_onTop; }

bool Toplevel::CoversEverything() const
{
    auto const* root = Root();
    if (root->m_placement != Placement::Fullscreen || m_server.IsMenuInFront())
        return false;
    auto const* focused = m_server.FocusedToplevel();
    return !focused || !focused->m_mapped || focused->Root() == root || focused->IsOnTop() || focused->CurrentOutput() != root->CurrentOutput();
}

void Toplevel::UpdateLayer()
{
    auto const layer = m_isAbove          ? Layer::Overlay
        : CoversEverything()              ? Layer::Fullscreen
        : !IsOnTop()                      ? Layer::Windows
        : m_server.HasFullscreen()        ? Layer::OnTopOfFullscreen
                                          : Layer::WindowsOnTop;
    wlr_scene_node_reparent(&m_tree->node, m_server.LayerTree(layer));
}

void Toplevel::StayAbove(bool isWanted)
{
    if (std::exchange(m_isAbove, isWanted) == isWanted)
        return;
    UpdateLayer();
    Raise();
    m_server.GetInput().Refresh();
}

void Toplevel::SetAlwaysOnTop(bool onTop)
{
    if (m_onTop == onTop)
        return;
    m_onTop = onTop;
    UpdateLayer();
    m_server.UpdateLayers();
    Raise();
    m_server.GetInput().Refresh();
    m_server.Shell().ToplevelChanged(*this);
}

wlr_box Toplevel::TitleBarOf(wlr_box const& content) const
{
    int const height = m_server.CurrentTheme()[MetricRole::CaptionHeight];
    return { content.x, content.y - height - 1, content.width, height };
}

void Toplevel::PlaceFrame(wlr_box const& frame)
{
    m_flyingTo.reset();
    if (m_placement != Placement::Floating)
        ChangePlacement(Placement::Floating);
    auto const insets = Insets();
    MoveTo(frame.x + insets.left, frame.y + insets.top);
    if (IsResizable())
        RequestSize(std::max(1, frame.width - insets.left - insets.right), std::max(1, frame.height - insets.top - insets.bottom));
}

void Toplevel::HasFlown()
{
    if (std::exchange(m_isLeaving, false))
        UpdateVisibility();
    if (auto const placement = std::exchange(m_flyingTo, std::nullopt); placement && m_mapped)
        ChangePlacement(*placement);
}

void Toplevel::SetMinimized(bool minimized)
{
    if (!m_mapped || m_minimized == minimized)
        return;
    m_minimized = minimized;
    if (auto const placement = std::exchange(m_flyingTo, std::nullopt))
        ChangePlacement(*placement);
    Sound::Play(minimized ? "Minimize" : "RestoreUp");
    bool const isPossible = IsOnCurrentWorkspace() && m_server.Motions().ArePossible();
    if (isPossible && minimized && HasMotion())
        m_server.Motions().Minimize(*this, m_taskbarButton);
    if (IsOnCurrentWorkspace() && !isPossible) {
        auto const bar = TitleBarOf(Geometry());
        m_isLeaving = m_server.AnimateWindow(minimized ? bar : m_taskbarButton, minimized ? m_taskbarButton : bar, Title(), SmallIcon()) && minimized;
    }
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_minimized(m_foreign, minimized);
    UpdateVisibility();
    if (!minimized) {
        m_server.Focus(this);
        if (isPossible && HasMotion() && !m_server.Motions().Restore(*this, m_taskbarButton))
            m_server.Motions().Open(*this);
    } else {
        m_server.GetInput().Forget(this);
        // The pointer is still where the button was, which would be lit when it returns.
        SetButtons(-1, -1);
        if (m_server.FocusedToplevel() == this)
            m_server.FocusMostRecent();
        m_server.Motions().ToFront(*this);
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
    wlr_scene_node_set_enabled(&m_tree->node, IsVisible() || (m_isLeaving && IsOnCurrentWorkspace()));
    wlr_scene_node_set_enabled(&m_popups->node, IsVisible());
    if (m_mapped)
        SendVisible(IsVisible());
    m_server.UpdateIdleInhibitors();
}

void Toplevel::Raise()
{
    wlr_scene_node_raise_to_top(&m_tree->node);
    // Its dialogs stay above it.
    for (auto const& other : m_server.Toplevels()) {
        if (other->Parent() == this)
            other->Raise();
    }
    m_server.Motions().KeepInFront();
}

void Toplevel::SetAttention(bool wanted)
{
    if ((wanted && m_activated) || wanted == m_wantsAttention)
        return;
    m_wantsAttention = wanted;
    m_server.Shell().AttentionChanged(*this);
}

void Toplevel::SetActivated(bool activated)
{
    m_activated = activated;
    if (activated)
        SetAttention(false);
    if (IsReady())
        SendActivated(activated);
    if (m_foreign)
        wlr_foreign_toplevel_handle_v1_set_activated(m_foreign, activated);
    RefreshFrame();
}

void Toplevel::DecorationChanged()
{
    // The frame's space belongs to the content now, or the other way round.
    if (m_mapped && m_placement != Placement::Floating)
        ApplyPlacement();
    RefreshFrame();
}

void Toplevel::RefreshFrame(bool force)
{
    if (!m_mapped)
        return;
    auto const insets = Insets();
    auto const box = Geometry();
    m_lastFrame = { -insets.left, -insets.top, box.width + insets.left + insets.right, box.height + insets.top + insets.bottom };
    UpdateShadow();
    UpdateGeometryLabel(force);
    if (!HasFrame()) {
        m_frame.reset();
        return;
    }
    if (!m_frame) {
        m_frame = std::make_unique<Frame>(m_server, m_tree, this);
        force = true;
    }
    Frame::Look look;
    look.width = box.width;
    look.height = box.height;
    look.title = ShownTitle();
    look.icon = SmallIcon();
    look.state = m_activated ? WindowState::Active : WindowState::Inactive;
    look.maximized = m_placement == Placement::Maximized;
    look.canMinimize = CanMinimize();
    look.canMaximize = CanMaximize() && !m_hangs;
    look.keepsIcon = m_byTray;
    // The question about a program that hangs has its icon.
    if (auto const* hanging = m_server.Hanging(); hanging && AppId() == s_hangQuestion && XdgPaths::IsSince("Vista")) {
        look.icon = hanging->SmallIcon();
        look.keepsIcon = true;
    }
    look.resizable = IsResizable();
    look.hovered = m_hoveredButton;
    look.pressed = m_pressedButton;
    look.glass = m_server.HasGlass();
    look.glassTop = std::clamp(m_glassTop, 0, box.height);
    look.glassBottom = std::clamp(m_glassBottom, 0, box.height - look.glassTop);
    // A program whose title begins with a space without width only wants the taskbar to
    // show it, as Media Player 12 does while something plays.
    if (look.title.starts_with("\u200B"))
        look.title.clear();
    // Dialogs for files have their title above the address, and say so with this.
    if (look.title.starts_with("\u2060")) {
        look.title.erase(0, 3);
        look.showsTitle = look.keepsIcon = look.glassTop > 0;
    } else if (look.glassTop > 0) {
        look.title.clear();
    }
    m_frame->Update(look, m_server.CurrentTheme(), m_server.TitleText(), force);

    static bool const s_testGlass = std::getenv("VITRE_TEST_GLASS");
    if (!s_testGlass)
        return;
    if (!m_testGlass) {
        m_testGlass = std::make_unique<GlassNode>(m_server.GetSceneRenderer(), m_tree);
        wlr_scene_node_lower_to_bottom(m_testGlass->Node()); // below the frame, which would shine into it
    }
    auto const& frame = m_lastFrame;
    Glass glass;
    glass.area = { frame.x - 16, frame.y - 16, frame.width + 32, frame.height + 32 };
    glass.hole = frame;
    glass.corner = 8;
    glass.tint = { 0, 0, 1, 0.25f };
    m_testGlass->Update(glass);
}

void Toplevel::ExtendGlass(int top, int bottom)
{
    bool const isNew = std::exchange(m_glassTop, top) != top;
    if (std::exchange(m_glassBottom, bottom) != bottom || isNew)
        RefreshFrame();
}

void Toplevel::SetOwnIcon(OwnIcon icon)
{
    if (icon == m_ownIcon)
        return;
    m_ownIcon = std::move(icon);
    m_smallIcon.reset();
    if (auto const pixels = m_ownIcon.At(WindowIcons::Size); !pixels.empty())
        std::copy(pixels.begin(), pixels.end(), m_smallIcon.emplace().begin());
    RefreshFrame(true);
    m_server.Shell().IconChanged(*this);
}

WindowIcons::Pixels const* Toplevel::SmallIcon() const
{
    auto const* known = m_server.Icons().For(AppId());
    return known ? known : m_smallIcon ? &*m_smallIcon : nullptr;
}

std::vector<std::uint32_t> Toplevel::LargeIcon() const
{
    if (!m_ownIcon.IsEmpty() && !m_server.Icons().For(AppId()))
        return m_ownIcon.At(WindowIcons::LargeSize);
    return m_server.Icons().Large(AppId());
}

void Toplevel::MarkAsDialog()
{
    m_dialog = true;
    RefreshFrame();
}

bool Toplevel::IsResizable() const
{
    auto const limits = SizeLimits();
    return limits.maxWidth <= 0 || limits.maxHeight <= 0 || limits.maxWidth > limits.minWidth || limits.maxHeight > limits.minHeight;
}

bool Toplevel::CanMaximize() const
{
    // It may have become one while maximized, and must have a way back.
    return m_placement == Placement::Maximized || (IsResizable() && CanMinimize());
}

void Toplevel::UpdateShadow()
{
    // Clients that draw their own frame also draw their own shadow, and frames of
    // glass have one.
    if (!m_server.Shadows(Server::ShadowOf::Window) || !HasFrame() || m_server.HasGlass() || m_placement == Placement::Maximized) {
        m_shadow.reset();
        return;
    }
    if (!m_shadow)
        m_shadow = std::make_unique<Shadow>(m_tree);
    auto const box = Geometry();
    auto const insets = Insets();
    m_shadow->Update(m_server.Shadows(Server::ShadowOf::Window)->For(m_activated),
        { -insets.left, -insets.top, box.width + insets.left + insets.right, box.height + insets.top + insets.bottom });
}

void Toplevel::UpdateGeometryLabel(bool force)
{
    if (!m_geometryLabel)
        return;
    auto const box = Geometry();
    auto const insets = Insets();
    m_geometryLabel->Update(box,
        { box.x - insets.left, box.y - insets.top, box.width + insets.left + insets.right, box.height + insets.top + insets.bottom }, force);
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
    auto const when = m_server.WhenToShowGeometry();
    bool const show = grabbed && (when == Server::ShowGeometry::MoveAndResize || when == (m_resizing ? Server::ShowGeometry::Resize : Server::ShowGeometry::Move));
    m_geometryLabel = show ? std::make_unique<GeometryLabel>(m_server) : nullptr;
    RefreshFrame();
}

// Programs that hang

static constexpr int s_hangTime = 5000;   // milliseconds, as in Windows
static constexpr int s_whiteDelay = 1100; // from the title to the white, as filmed
static constexpr int s_whiteTime = 360;
static constexpr double s_white = 0.608;
static constexpr int s_hangCheck = 500;
static constexpr int s_whiteStep = 16;

std::string Toplevel::ShownTitle() const 
{
    if (!m_hangs)
        return Title();
    auto text = Translated("%1 (Not Responding)");
    if (auto const place = text.find("%1"); place != std::string::npos)
        text.replace(place, 2, Title());
    return text;
}

void Toplevel::Touched()
{
    if (m_isWatched || !m_mapped)
        return;
    m_isWatched = true;
    m_isClicked = false;
    m_hangTime = std::chrono::steady_clock::now();
    if (HasAnswered()) {
        m_pingTimedOut = false;
        Ping();
    }
    if (!m_hangTimer) {
        m_hangTimer = wl_event_loop_add_timer(wl_display_get_event_loop(m_server.Display()), [](void* data) {
            static_cast<Toplevel*>(data)->WatchHanging();
            return 0; }, this);
    }
    wl_event_source_timer_update(m_hangTimer, s_hangCheck);
}

// What is in it turns white once the user clicks there, or if that is what it doesn't answer to.
void Toplevel::Clicked()
{
    if (!std::exchange(m_isClicked, true) && m_hangs) {
        m_whiteSince = std::chrono::steady_clock::now();
        wl_event_source_timer_update(m_hangTimer, 1);
    }
}

void Toplevel::WatchHanging()
{
    // After a while, wlroots gives up and would call it answered.
    if (std::exchange(m_pingTimedOut, false)) {
        m_responding = false;
        Ping();
    } else if (HasAnswered() || !m_mapped) {
        m_isWatched = false;
        SetHangs(false);
        return;
    }
    double const time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_hangTime).count();
    int next = s_hangCheck;
    if (!m_hangs) {
        // Not a game that loads
        if (time >= s_hangTime && m_placement != Placement::Fullscreen)
            SetHangs(true);
    } else if (double const waited = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_whiteSince).count(); m_isClicked && XdgPaths::IsSince("Vista") && waited >= -s_hangCheck) {
        double const part = std::clamp(waited / s_whiteTime, 0.0, 1.0);
        if (part < 1)
            next = s_whiteStep;
        if (m_white) {
            float const white = float(part * s_white);
            float const color[4] = { white, white, white, white };
            wlr_scene_rect_set_color(m_white, color);
        }
    }
    wl_event_source_timer_update(m_hangTimer, next);
}

void Toplevel::SetHangs(bool hangs)
{
    if (std::exchange(m_hangs, hangs) == hangs)
        return;
    m_hangTime = std::chrono::steady_clock::now();
    if (hangs) {
        // It also takes the clicks, which the program would get all at once later.
        float const nothing[4] = { 0, 0, 0, 0 };
        auto const box = Geometry();
        m_white = wlr_scene_rect_create(m_tree, box.width, box.height, nothing);
        m_whiteSince = m_hangTime + std::chrono::milliseconds(s_whiteDelay);
    } else if (m_white) {
        wlr_scene_node_destroy(&std::exchange(m_white, nullptr)->node);
    }
    TitleChanged();
    if (m_mapped)
        m_server.GetInput().Refresh(); // the pointer is another one above it
}

void Toplevel::AskToClose()
{
    if (!m_hangs) {
        Close();
        Touched();
        return;
    }
    m_server.SetHanging(this);
    if (!m_server.Shell().AskAboutHanging(*this))
        Close();
}

bool Toplevel::IsResponding()
{
    using Clock = std::chrono::steady_clock;
    if (HasAnswered()) {
        m_responding = !std::exchange(m_pingTimedOut, false);
        m_silentSince.reset();
        Ping();
    } else if (!m_silentSince) {
        m_silentSince = Clock::now();
    } else if (Clock::now() - *m_silentSince > std::chrono::seconds(3)) {
        m_responding = false;
    }
    return m_responding;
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
