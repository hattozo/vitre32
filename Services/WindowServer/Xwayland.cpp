// SPDX-License-Identifier: BSD-2-Clause
#include "Xwayland.h"

#include "Input.h"
#include "Monitors.h"
#include "PopupEffects.h"
#include "Output.h"
#include "Toplevel.h"

#include <LibVitreCore/ProcessList.h>
#include <LibVitreCore/Sound.h>

#include <xcb/randr.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <string_view>
#include <utility>
#include <vector>

namespace Vitre {

#if WLR_HAS_XWAYLAND

namespace {

void Manage(Server&, wlr_xwayland_surface*);
wlr_xwayland* s_xwayland; // there is only one

// Shows a surface. The scene removes a surface's nodes by itself when the
// surface is destroyed, which may happen before or after we hear of it.
class SurfaceNode {
public:
    ~SurfaceNode() { Hide(); }

    wlr_scene_tree* Show(wlr_scene_tree* parent, wlr_surface* surface)
    {
        Hide();
        m_tree = wlr_scene_subsurface_tree_create(parent, surface);
        m_destroy.Connect(m_tree->node.events.destroy, [this](void*) {
            m_destroy.Disconnect();
            m_tree = nullptr;
        });
        return m_tree;
    }
    void Hide()
    {
        if (m_tree)
            wlr_scene_node_destroy(&m_tree->node); // calls the listener
    }
    wlr_scene_tree* Tree() const { return m_tree; }

private:
    wlr_scene_tree* m_tree { nullptr };
    WlListener m_destroy;
};

// Xwayland may send a window's first picture before the message that says which
// window it is for. wlroots 0.20.2 then waits for a second picture, which may
// never come. Later versions do the same as this.
void MapIfAlreadyDrawn(wlr_surface* surface)
{
    if (!surface->mapped && wlr_surface_has_buffer(surface))
        wlr_surface_map(surface);
}

// An ordinary X11 window.
class XwaylandToplevel final : public Toplevel {
public:
    XwaylandToplevel(Server& server, wlr_xwayland_surface* window)
        : Toplevel(server)
        , m_window(window)
    {
        window->data = this;
        auto& events = window->events;
        // The surface comes and goes separately from the window.
        m_associate.Connect(events.associate, [this](void*) { Associated(); });
        m_dissociate.Connect(events.dissociate, [this](void*) { Dissociated(); });
        m_destroy.Connect(events.destroy, [this](void*) { GetServer().RemoveToplevel(this); });
        m_pingTimeout.Connect(events.ping_timeout, [this](void*) { PingTimedOut(); });
        m_overrideRedirect.Connect(events.set_override_redirect, [this](void*) {
            if (!m_window->override_redirect)
                return;
            // It turned into a menu or the like.
            auto& s = GetServer();
            auto* w = m_window;
            s.RemoveToplevel(this);
            Manage(s, w);
        });
        m_requestConfigure.Connect(events.request_configure, [this](void* data) {
            auto const* event = static_cast<wlr_xwayland_surface_configure_event*>(data);
            // The size is up to the client, but where the window is only for menus.
            if (!IsMapped()) {
                m_width = event->width;
                m_height = event->height;
                wlr_xwayland_surface_configure(m_window, event->x, event->y, event->width, event->height);
            } else if (GetPlacement() == Placement::Floating) {
                m_width = event->width;
                m_height = event->height;
                if (PlacesItself() && !IsGrabbed())
                    MoveTo(event->x, event->y);
                else
                    Acknowledge();
            } else {
                Acknowledge();
            }
        });
        m_requestMove.Connect(events.request_move, [this](void*) { GetServer().GetInput().ClientRequestedMove(*this); });
        m_requestResize.Connect(events.request_resize, [this](void* data) {
            GetServer().GetInput().ClientRequestedResize(*this, static_cast<wlr_xwayland_resize_event*>(data)->edges);
        });
        m_requestMinimize.Connect(events.request_minimize, [this](void* data) {
            SetMinimized(static_cast<wlr_xwayland_minimize_event*>(data)->minimize);
        });
        m_requestMaximize.Connect(events.request_maximize, [this](void*) {
            if (IsMapped())
                RequestedMaximized(m_window->maximized_horz && m_window->maximized_vert);
        });
        m_requestFullscreen.Connect(events.request_fullscreen, [this](void*) {
            if (IsMapped())
                RequestedFullscreen(m_window->fullscreen);
        });
        m_requestActivate.Connect(events.request_activate, [this](void*) {
            if (IsMapped())
                GetServer().Focus(this);
        });
        m_setTitle.Connect(events.set_title, [this](void*) { TitleChanged(); });
        m_setClass.Connect(events.set_class, [this](void*) { AppIdChanged(); });
        m_setDecorations.Connect(events.set_decorations, [this](void*) { DecorationChanged(); });
        if (window->surface)
            Associated();
    }

    ~XwaylandToplevel() override
    {
        m_window->data = nullptr;
        if (m_window->surface)
            m_window->surface->data = nullptr;
    }

    wlr_surface* Surface() const override { return m_window->surface; }
    std::string Title() const override { return m_window->title ? m_window->title : ""; }
    std::string AppId() const override { return m_window->class_ ? m_window->class_ : ""; }
    Toplevel const* Parent() const override
    {
        return m_window->parent ? dynamic_cast<Toplevel*>(static_cast<SceneOwner*>(m_window->parent->data)) : nullptr;
    }
    wlr_box SurfaceGeometry() const override
    {
        // What is on screen, which lags behind the window's own idea of it.
        if (auto const* surface = m_window->surface; surface && surface->current.width > 0)
            return { 0, 0, surface->current.width, surface->current.height };
        return { 0, 0, m_window->width, m_window->height };
    }
    void Close() override { wlr_xwayland_surface_close(m_window); }
    pid_t ProcessId() const override { return m_window->pid; }
    void Ping() override
    {
        // Others would never answer.
        auto* connection = wlr_xwayland_get_xwm_connection(s_xwayland);
        static xcb_atom_t const s_ping = [&] {
            static constexpr char name[] = "_NET_WM_PING";
            auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, sizeof name - 1, name), nullptr);
            auto const atom = reply ? reply->atom : xcb_atom_t(XCB_ATOM_NONE);
            std::free(reply);
            return atom;
        }();
        auto const* end = m_window->protocols + m_window->protocols_len;
        if (std::find(static_cast<xcb_atom_t const*>(m_window->protocols), end, s_ping) != end)
            wlr_xwayland_surface_ping(m_window);
    }
    bool HasAnswered() const override { return !m_window->pinging; }

private:
    void Associated()
    {
        auto* surface = m_window->surface;
        surface->data = Tree();
        m_scene.Show(Tree(), surface);
        m_commit.Connect(surface->events.commit, [this](void*) {
            Committed();
            LookForMessage();
        });
        m_map.Connect(surface->events.map, [this](void*) {
            m_width = m_window->width;
            m_height = m_window->height;
            Mapped();
            m_looks = 0;
            m_mappedAt = std::chrono::steady_clock::now();
            LookForMessage();
            if (m_window->fullscreen)
                RequestedFullscreen(true);
            else if (m_window->maximized_horz && m_window->maximized_vert)
                RequestedMaximized(true);
        });
        m_unmap.Connect(surface->events.unmap, [this](void*) { Unmapped(); });
        MapIfAlreadyDrawn(surface);
    }

    // The sound of a message box, once it has drawn its icon
    void LookForMessage()
    {
        using namespace std::chrono_literals;
        if (!IsMapped() || m_looks >= 20 || IsResizable() || m_window->width > 1000 || m_window->height > 600)
            return;
        ++m_looks;
        auto const* event = std::chrono::steady_clock::now() - m_mappedAt < 1s ? GetServer().Messages().EventFor(GetServer().Renderer(), m_window->surface) : nullptr;
        if (!event)
            return;
        Sound::Play(event);
        m_looks = 20;
    }

    void Dissociated()
    {
        for (auto* listener : { &m_commit, &m_map, &m_unmap })
            listener->Disconnect();
        m_scene.Hide();
    }

    bool IsReady() const override { return m_window->surface; }

    std::uint32_t RequestSize(int width, int height) override
    {
        if (width > 0 && height > 0) {
            m_width = width;
            m_height = height;
            Acknowledge();
        }
        return 0;
    }

    bool HasReached(std::uint32_t) const override
    {
        auto const shown = SurfaceGeometry();
        return shown.width == m_width && shown.height == m_height;
    }

    void SendPlacement() override
    {
        bool const maximized = GetPlacement() == Placement::Maximized;
        wlr_xwayland_surface_set_maximized(m_window, maximized, maximized);
        wlr_xwayland_surface_set_fullscreen(m_window, GetPlacement() == Placement::Fullscreen);
    }

    void SendActivated(bool activated) override
    {
        wlr_xwayland_surface_activate(m_window, activated);
        if (activated)
            wlr_xwayland_surface_restack(m_window, nullptr, XCB_STACK_MODE_ABOVE);
    }

    void SendVisible(bool) override { wlr_xwayland_surface_set_minimized(m_window, IsMinimized()); }
    std::uint32_t SendResizing(bool) override { return 0; }
    // X11 programs place their menus from what they think their position is.
    void SendPosition() override { Acknowledge(); }
    void Acknowledge() override
    {
        // Not m_window's own size, which goes back to older ones while the
        // X server catches up with a series of requests.
        wlr_xwayland_surface_configure(m_window, std::int16_t(X()), std::int16_t(Y()), std::uint16_t(m_width), std::uint16_t(m_height));
    }

    Limits SizeLimits() const override
    {
        Limits limits;
        auto const* hints = m_window->size_hints;
        if (hints && hints->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
            limits.minWidth = hints->min_width;
            limits.minHeight = hints->min_height;
        }
        if (hints && hints->flags & XCB_ICCCM_SIZE_HINT_P_MAX_SIZE) {
            limits.maxWidth = hints->max_width;
            limits.maxHeight = hints->max_height;
        }
        return limits;
    }

    // Many programs for Windows make their menus of ordinary windows (those
    // with Qt, or Photoshop), which Wine leaves to us. They have no frame and
    // belong to another window.
    bool PlacesItself() const { return !IsDecorated() && (m_window->parent || m_window->skip_taskbar); }
    std::optional<std::pair<int, int>> OwnPlace() const override
    {
        auto const* hints = m_window->size_hints;
        if (!PlacesItself() || !hints || !(hints->flags & (XCB_ICCCM_SIZE_HINT_US_POSITION | XCB_ICCCM_SIZE_HINT_P_POSITION)))
            return {};
        return std::pair(int(m_window->x), int(m_window->y));
    }

    bool HasParent() const override { return m_window->parent; }

    bool IsDecorated() const override
    {
        return m_window->decorations == WLR_XWAYLAND_SURFACE_DECORATIONS_ALL
            && !wlr_xwayland_surface_has_window_type(m_window, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH);
    }

    bool IsInTaskbar() const override
    {
        return !m_window->skip_taskbar && !wlr_xwayland_surface_has_window_type(m_window, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH);
    }

    wlr_xwayland_surface* m_window;
    SurfaceNode m_scene;
    int m_looks { 0 }; // for a message box
    std::chrono::steady_clock::time_point m_mappedAt;
    int m_width { 1 }; // as last requested
    int m_height { 1 };
    WlListener m_pingTimeout;
    WlListener m_associate;
    WlListener m_dissociate;
    WlListener m_destroy;
    WlListener m_overrideRedirect;
    WlListener m_commit;
    WlListener m_map;
    WlListener m_unmap;
    WlListener m_requestConfigure;
    WlListener m_requestMove;
    WlListener m_requestResize;
    WlListener m_requestMinimize;
    WlListener m_requestMaximize;
    WlListener m_requestFullscreen;
    WlListener m_requestActivate;
    WlListener m_setTitle;
    WlListener m_setClass;
    WlListener m_setDecorations;
};

// A menu, tooltip or the like, which places itself ("override redirect").
// Deletes itself together with its window.
class XwaylandPopup final : public SceneOwner {
public:
    XwaylandPopup(Server& server, wlr_xwayland_surface* window)
        : m_server(server)
        , m_window(window)
    {
        window->data = nullptr; // not a Toplevel
        auto& events = window->events;
        m_associate.Connect(events.associate, [this](void*) { Associated(); });
        m_dissociate.Connect(events.dissociate, [this](void*) {
            Unmapped();
            m_map.Disconnect();
            m_unmap.Disconnect();
        });
        m_destroy.Connect(events.destroy, [this](void*) { delete this; });
        m_requestConfigure.Connect(events.request_configure, [this](void* data) {
            auto const* event = static_cast<wlr_xwayland_surface_configure_event*>(data);
            wlr_xwayland_surface_configure(m_window, event->x, event->y, event->width, event->height);
        });
        m_setGeometry.Connect(events.set_geometry, [this](void*) {
            if (auto* tree = m_scene.Tree())
                wlr_scene_node_set_position(&tree->node, m_window->x, m_window->y);
        });
        m_overrideRedirect.Connect(events.set_override_redirect, [this](void*) {
            if (m_window->override_redirect)
                return;
            auto& s = m_server;
            auto* w = m_window;
            delete this;
            Manage(s, w);
        });
        if (window->surface)
            Associated();
    }

private:
    ~XwaylandPopup() override { Unmapped(); }

    void Associated()
    {
        m_map.Connect(m_window->surface->events.map, [this](void*) { Mapped(); });
        m_unmap.Connect(m_window->surface->events.unmap, [this](void*) { Unmapped(); });
        if (m_window->surface->mapped)
            Mapped();
        else
            MapIfAlreadyDrawn(m_window->surface);
    }

    void Mapped()
    {
        auto* tree = m_scene.Show(m_server.LayerTree(Layer::Overlay), m_window->surface);
        tree->node.data = this;
        wlr_scene_node_set_position(&tree->node, m_window->x, m_window->y);
        m_server.Effects().Appear(&tree->node, &tree->node, { 0, 0, m_window->surface->current.width, m_window->surface->current.height }, {});
        UpdateShadow();
        m_commit.Connect(m_window->surface->events.commit, [this](void*) {
            UpdateShadow();
            if (auto* shown = m_scene.Tree())
                m_server.Effects().Refresh(&shown->node);
        });
        if (wlr_xwayland_surface_override_redirect_wants_focus(m_window)
            && wlr_xwayland_surface_icccm_input_model(m_window) != WLR_ICCCM_INPUT_MODEL_NONE) {
            m_tookFocus = true;
            m_server.GetInput().FocusKeyboard(m_window->surface);
        }
        m_server.GetInput().Refresh();
    }

    // Menus say what they are, but those of Wine are dialogs that belong to a
    // window. Its dropdowns belong to none.
    Server::ShadowOf const* Kind() const
    {
        static constexpr auto s_menu = Server::ShadowOf::Menu;
        static constexpr auto s_tooltip = Server::ShadowOf::Tooltip;
        auto const is = [this](wlr_xwayland_net_wm_window_type type) { return wlr_xwayland_surface_has_window_type(m_window, type); };
        if (is(WLR_XWAYLAND_NET_WM_WINDOW_TYPE_TOOLTIP))
            return &s_tooltip;
        bool const isOfWine = m_window->class_ && std::string_view(m_window->class_).ends_with(".exe");
        if (is(WLR_XWAYLAND_NET_WM_WINDOW_TYPE_MENU) || is(WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DROPDOWN_MENU) || is(WLR_XWAYLAND_NET_WM_WINDOW_TYPE_POPUP_MENU)
            || (isOfWine && m_window->parent && is(WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DIALOG)))
            return &s_menu;
        return nullptr;
    }

    void UpdateShadow()
    {
        auto* tree = m_scene.Tree();
        auto const* kind = Kind();
        // What is translucent has a shape or a shadow of its own.
        auto const* images = kind && m_server.HasXpShadows() && !m_window->has_alpha ? m_server.Shadows(*kind) : nullptr;
        if (!tree || !images) {
            m_shadow.reset();
            return;
        }
        if (!m_shadow)
            m_shadow = std::make_unique<Shadow>(tree);
        auto const& size = m_window->surface->current;
        m_shadow->Update(images->For(false), { 0, 0, size.width, size.height });
    }

    void Unmapped()
    {
        m_commit.Disconnect();
        m_shadow.reset();
        if (auto* tree = m_scene.Tree())
            m_server.Effects().Vanish(&tree->node);
        m_scene.Hide();
        if (m_tookFocus)
            m_server.Focus(m_server.FocusedToplevel());
        m_tookFocus = false;
    }

    Server& m_server;
    wlr_xwayland_surface* m_window;
    SurfaceNode m_scene;
    std::unique_ptr<Shadow> m_shadow;
    bool m_tookFocus { false };
    WlListener m_commit;
    WlListener m_associate;
    WlListener m_dissociate;
    WlListener m_destroy;
    WlListener m_map;
    WlListener m_unmap;
    WlListener m_requestConfigure;
    WlListener m_setGeometry;
    WlListener m_overrideRedirect;
};

void Manage(Server& server, wlr_xwayland_surface* window)
{
    if (window->override_redirect)
        new XwaylandPopup(server, window);
    else
        server.AddToplevel(std::make_unique<XwaylandToplevel>(server, window));
}

}

std::unique_ptr<Xwayland> Xwayland::Create(Server& server, wlr_compositor* compositor, std::function<void()> ready)
{
    auto* xwayland = wlr_xwayland_create(server.Display(), compositor, false);
    if (!xwayland) {
        wlr_log(WLR_ERROR, "Xwayland is not available, so X11 programs will not work");
        return nullptr;
    }
    return std::unique_ptr<Xwayland>(new Xwayland(server, xwayland, std::move(ready)));
}

Xwayland::Xwayland(Server& server, wlr_xwayland* xwayland, std::function<void()> ready)
    : m_server(server)
    , m_xwayland(xwayland)
{
    s_xwayland = m_xwayland;
    m_primaryTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<Xwayland*>(data)->UpdatePrimaryScreen();
        return 0; }, this);
    wlr_xwayland_set_seat(xwayland, server.GetInput().Seat());
    m_newSurface.Connect(xwayland->events.new_surface, [this](void* data) {
        auto* window = static_cast<wlr_xwayland_surface*>(data);
        NoticeProgram(window);
        Manage(m_server, window);
    });
    m_readyListener.Connect(xwayland->events.ready, [this, ready = std::move(ready)](void*) {
        m_ready = true;
        UpdateWorkArea();
        // The pointer over X11 windows that don't choose one.
        if (auto* cursor = wlr_xcursor_manager_get_xcursor(m_server.GetInput().CursorTheme(), "default", 1)) {
            auto* image = cursor->images[0];
            wlr_xwayland_set_cursor(m_xwayland, wlr_xcursor_image_get_buffer(image), std::int32_t(image->hotspot_x), std::int32_t(image->hotspot_y));
        }
        ready();
    });
}

Xwayland::~Xwayland()
{
    m_newSurface.Disconnect();
    m_readyListener.Disconnect();
    wl_event_source_remove(m_primaryTimer);
    wlr_xwayland_destroy(m_xwayland);
}

char const* Xwayland::DisplayName() const { return m_xwayland->display_name; }

// The space for maximized windows. A program like Wine looks for it itself.
void Xwayland::UpdateWorkArea()
{
    if (!m_ready || m_server.Outputs().empty())
        return;
    // What GNOME made up, as the standard has only one area for all screens.
    std::vector<std::uint32_t> areas;
    int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
    auto const* main = m_server.GetMonitors().Main();
    for (auto const& output : m_server.Outputs()) {
        auto const all = output->Area();
        auto const usable = output->UsableArea();
        // The main screen first.
        auto at = output.get() == main ? areas.begin() : areas.end();
        for (int const value : { usable.x, usable.y, usable.width, usable.height })
            at = areas.insert(at, std::uint32_t(std::max(0, value))) + 1;
        left = std::min(left, all.x);
        top = std::min(top, all.y);
        right = std::max(right, all.x + all.width);
        bottom = std::max(bottom, all.y + all.height);
    }
    // For the standard, all screens without what panels take at the outer edges.
    wlr_box area { left, top, right - left, bottom - top };
    for (auto const& output : m_server.Outputs()) {
        auto const all = output->Area();
        auto const usable = output->UsableArea();
        int const right2 = area.x + area.width;
        int const bottom2 = area.y + area.height;
        int const x = all.x == left ? std::max(area.x, usable.x) : area.x;
        int const y = all.y == top ? std::max(area.y, usable.y) : area.y;
        area = { x, y,
            (all.x + all.width == right ? std::min(right2, usable.x + usable.width) : right2) - x,
            (all.y + all.height == bottom ? std::min(bottom2, usable.y + usable.height) : bottom2) - y };
    }
    wlr_xwayland_set_workareas(m_xwayland, &area, 1);

    auto* connection = wlr_xwayland_get_xwm_connection(m_xwayland);
    auto const atom = [&](std::string_view name) {
        auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, std::uint16_t(name.size()), name.data()), nullptr);
        auto const result = reply ? reply->atom : xcb_atom_t(XCB_ATOM_NONE);
        std::free(reply);
        return result;
    };
    auto const root = xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root;
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, root, atom("_GTK_WORKAREAS_D0"), XCB_ATOM_CARDINAL, 32, std::uint32_t(areas.size()), areas.data());
    if (!std::exchange(m_toldWorkAreas, true)) {
        auto const supported = atom("_GTK_WORKAREAS");
        xcb_change_property(connection, XCB_PROP_MODE_APPEND, root, atom("_NET_SUPPORTED"), XCB_ATOM_ATOM, 32, 1, &supported);
    }
    xcb_flush(connection);
    m_primaryAttempts = 20;
    UpdatePrimaryScreen();
}

void Xwayland::NoticeProgram(wlr_xwayland_surface* window)
{
    if (window->pid <= 0 || !m_knownPrograms.insert(window->pid).second)
        return;
    // It draws the desktop of Wine, and always comes first.
    auto const processes = ReadProcesses();
    auto const it = std::find_if(processes.begin(), processes.end(), [&](auto const& process) { return process.pid == window->pid; });
    if (it == processes.end() || it->name.find("explorer.exe") == std::string::npos)
        return;
    m_primaryAttempts = 20;
    wl_event_source_timer_update(m_primaryTimer, 200); // once it listens
}

void Xwayland::UpdatePrimaryScreen()
{
    auto const* main = m_server.GetMonitors().Main();
    if (!m_ready || !main)
        return;
    auto* connection = wlr_xwayland_get_xwm_connection(m_xwayland);
    auto const root = xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root;
    std::string_view const wanted = main->Handle()->name;
    bool found = false;
    if (auto* resources = xcb_randr_get_screen_resources_current_reply(connection, xcb_randr_get_screen_resources_current(connection, root), nullptr)) {
        auto const* outputs = xcb_randr_get_screen_resources_current_outputs(resources);
        for (int i = 0; i < resources->num_outputs && !found; ++i) {
            auto* info = xcb_randr_get_output_info_reply(connection, xcb_randr_get_output_info(connection, outputs[i], resources->config_timestamp), nullptr);
            if (!info)
                continue;
            std::string_view const name(reinterpret_cast<char const*>(xcb_randr_get_output_info_name(info)), std::size_t(xcb_randr_get_output_info_name_length(info)));
            found = name == wanted && info->connection == XCB_RANDR_CONNECTION_CONNECTED;
            if (found) {
                // Nobody would hear of it if it was this one before. They ask
                // after both, so they never see that there was none.
                xcb_randr_set_output_primary(connection, root, XCB_NONE);
                xcb_randr_set_output_primary(connection, root, outputs[i]);
            }
            std::free(info);
        }
        std::free(resources);
    }
    xcb_flush(connection);
    // Xwayland hears of a new screen when we do, and needs a moment.
    if (!found && m_primaryAttempts-- > 0)
        wl_event_source_timer_update(m_primaryTimer, 100);
}

#else

std::unique_ptr<Xwayland> Xwayland::Create(Server&, wlr_compositor*, std::function<void()>) { return nullptr; }
Xwayland::~Xwayland() = default;
char const* Xwayland::DisplayName() const { return ""; }
void Xwayland::UpdateWorkArea() { }
void Xwayland::UpdatePrimaryScreen() { }
void Xwayland::NoticeProgram(wlr_xwayland_surface*) { }

#endif

}
