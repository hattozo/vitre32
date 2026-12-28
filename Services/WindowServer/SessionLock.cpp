// SPDX-License-Identifier: BSD-2-Clause
#include "SessionLock.h"

#include <algorithm>

#include "Curtain.h"
#include "Input.h"
#include "Output.h"

namespace Vitre {

static constexpr int s_lockTimeout = 1000; // milliseconds

SessionLock::SessionLock(Server& server)
    : m_server(server)
{
    float const black[4] = { 0, 0, 0, 1 };
    m_background = wlr_scene_rect_create(server.LayerTree(Layer::Lock), 1, 1, black);
    wlr_scene_node_set_enabled(&server.LayerTree(Layer::Lock)->node, false);

    // A screen that is switched off shows nothing, and must not delay it.
    m_timer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<SessionLock*>(data)->SendLocked();
        return 0; }, this);

    auto* manager = wlr_session_lock_manager_v1_create(server.Display());
    m_newLock.Connect(manager->events.new_lock, [this](void* data) {
        auto* lock = static_cast<wlr_session_lock_v1*>(data);
        if (m_lock)
            wlr_session_lock_v1_destroy(lock); // tells the client that it was refused
        else
            Begin(lock);
    });
}

bool SessionLock::HasSurface() const
{
    return std::any_of(m_surfaces.begin(), m_surfaces.end(), [](auto const& surface) { return surface->surface->surface->mapped; });
}

SessionLock::~SessionLock() { wl_event_source_remove(m_timer); }

void SessionLock::Begin(wlr_session_lock_v1* lock)
{
    m_lock = lock;
    m_newSurface.Connect(lock->events.new_surface, [this](void* data) { AddSurface(static_cast<wlr_session_lock_surface_v1*>(data)); });
    m_unlock.Connect(lock->events.unlock, [this](void*) { End(); });
    m_destroy.Connect(lock->events.destroy, [this](void*) {
        for (auto* listener : { &m_newSurface, &m_unlock, &m_destroy })
            listener->Disconnect();
        m_lock = nullptr;
        if (m_locked)
            wlr_log(WLR_ERROR, "The lock program ended without unlocking, the session stays locked");
    });

    m_lockedSent = false;
    m_pending.clear();
    for (auto const& output : m_server.Outputs()) {
        if (output->Handle()->enabled)
            m_pending.insert(output->Handle());
    }
    if (!m_locked) {
        m_locked = true;
        m_beganInTheDark = !m_server.GetCurtain().IsOpen();
        m_server.GetInput().CancelEverything();
        for (int i = 0; i < int(Layer::Count); ++i)
            wlr_scene_node_set_enabled(&m_server.LayerTree(Layer(i))->node, Layer(i) == Layer::Lock || Layer(i) == Layer::Curtain);
        m_server.GetInput().FocusKeyboard(nullptr);
        m_server.GetInput().Refresh();
        m_server.UpdateIdleInhibitors();
    }
    OutputsChanged();
    if (m_pending.empty()) {
        SendLocked();
        return;
    }
    for (auto* output : m_pending)
        wlr_output_schedule_frame(output);
    wl_event_source_timer_update(m_timer, s_lockTimeout);
}

void SessionLock::End()
{
    m_locked = false;
    wl_event_source_timer_update(m_timer, 0);
    m_focused = nullptr;
    for (int i = 0; i < int(Layer::Count); ++i)
        wlr_scene_node_set_enabled(&m_server.LayerTree(Layer(i))->node, Layer(i) != Layer::Lock);
    m_server.GetCurtain().Open(); // which whoever unlocks has closed
    m_server.RestoreKeyboardFocus();
    m_server.GetInput().Refresh();
    m_server.UpdateIdleInhibitors();
}

void SessionLock::SendLocked()
{
    wl_event_source_timer_update(m_timer, 0);
    m_pending.clear();
    if (!m_lock || m_lockedSent)
        return;
    m_lockedSent = true;
    wlr_session_lock_v1_send_locked(m_lock);
}

void SessionLock::OutputShowedImage(wlr_output* output)
{
    if (m_pending.erase(output) && m_pending.empty())
        SendLocked();
}

void SessionLock::OutputRemoved(wlr_output* output) { OutputShowedImage(output); }

void SessionLock::OutputsChanged()
{
    wlr_box all {};
    wlr_output_layout_get_box(m_server.OutputLayout(), nullptr, &all);
    wlr_scene_rect_set_size(m_background, std::max(1, all.width), std::max(1, all.height));
    wlr_scene_node_set_position(&m_background->node, all.x, all.y);
    for (auto const& surface : m_surfaces)
        Arrange(*surface);
}

void SessionLock::Arrange(Surface& surface)
{
    if (!surface.surface->output || !surface.surface->output->data)
        return;
    auto const area = static_cast<Output*>(surface.surface->output->data)->Area();
    if (surface.tree)
        wlr_scene_node_set_position(&surface.tree->node, area.x, area.y);
    if (area.width == surface.width && area.height == surface.height)
        return;
    surface.width = area.width;
    surface.height = area.height;
    wlr_session_lock_surface_v1_configure(surface.surface, std::uint32_t(area.width), std::uint32_t(area.height));
}

void SessionLock::AddSurface(wlr_session_lock_surface_v1* handle)
{
    auto owned = std::make_unique<Surface>();
    auto* surface = owned.get();
    surface->surface = handle;
    surface->tree = wlr_scene_subsurface_tree_create(m_server.LayerTree(Layer::Lock), handle->surface);
    handle->surface->data = surface->tree;
    surface->treeDestroy.Connect(surface->tree->node.events.destroy, [surface](void*) {
        surface->treeDestroy.Disconnect();
        surface->tree = nullptr;
    });
    surface->map.Connect(handle->surface->events.map, [this, handle](void*) {
        if (!m_focused)
            Focus(handle->surface);
        // Not if it was dark before: then another user comes next.
        if (!m_beganInTheDark && !m_server.GetCurtain().IsReturning())
            m_server.GetCurtain().Open();
    });
    // The scene has the first picture only now, so the pointer was not above it before.
    surface->commit.Connect(handle->surface->events.commit, [this, surface, handle](void*) {
        if (!handle->surface->mapped)
            return;
        surface->commit.Disconnect();
        m_server.GetInput().Refresh();
    });
    surface->destroy.Connect(handle->events.destroy, [this, surface](void*) {
        bool const hadFocus = m_focused == surface->surface->surface;
        surface->surface->surface->data = nullptr;
        surface->treeDestroy.Disconnect();
        if (surface->tree)
            wlr_scene_node_destroy(&surface->tree->node);
        std::erase_if(m_surfaces, [&](auto const& other) { return other.get() == surface; });
        if (hadFocus)
            FocusAny();
    });
    m_surfaces.push_back(std::move(owned));
    Arrange(*surface);
}

void SessionLock::Focus(wlr_surface* surface)
{
    m_focused = surface;
    if (m_locked)
        m_server.GetInput().FocusKeyboard(surface);
}

void SessionLock::FocusAny()
{
    for (auto const& surface : m_surfaces) {
        if (surface->surface->surface->mapped) {
            Focus(surface->surface->surface);
            return;
        }
    }
    Focus(nullptr);
}

void SessionLock::PointerMoved(double x, double y)
{
    auto const* output = m_server.OutputAt(x, y);
    for (auto const& surface : m_surfaces) {
        auto* wanted = surface->surface->surface;
        if (output && surface->surface->output == output->Handle() && wanted->mapped && wanted != m_focused)
            Focus(wanted);
    }
}

}
