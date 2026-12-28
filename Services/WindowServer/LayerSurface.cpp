// SPDX-License-Identifier: BSD-2-Clause
#include "LayerSurface.h"

#include "Input.h"
#include "Output.h"
#include "Popup.h"

namespace Vitre {

static Layer LayerFor(zwlr_layer_shell_v1_layer layer)
{
    switch (layer) {
    case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
        return Layer::Background;
    case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
        return Layer::Bottom;
    case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
        return Layer::Top;
    case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
        break;
    }
    return Layer::Overlay;
}

LayerSurface::LayerSurface(Server& server, wlr_layer_surface_v1* surface)
    : m_server(server)
    , m_surface(surface)
    , m_scene(wlr_scene_layer_surface_v1_create(server.LayerTree(LayerFor(surface->pending.layer)), surface))
    , m_popups(wlr_scene_tree_create(m_scene->tree))
{
    surface->data = this;
    m_scene->tree->node.data = this;
    m_popups->node.data = this;
    surface->surface->data = m_popups; // the parent for popups
    m_popupsDestroy.Connect(m_popups->node.events.destroy, [this](void*) {
        m_popupsDestroy.Disconnect();
        m_popups = nullptr;
        m_surface->surface->data = nullptr;
    });
    PlacePopups();

    m_commit.Connect(surface->surface->events.commit, [this](void*) {
        auto const& state = m_surface->current;
        if (state.committed & WLR_LAYER_SURFACE_V1_STATE_LAYER)
            wlr_scene_node_reparent(&m_scene->tree->node, m_server.LayerTree(LayerFor(state.layer)));
        if (m_surface->initial_commit || state.committed)
            Arrange();
        // It may be below the pointer now, which it wants to hide or to change. As it is
        // mapped, the scene does not have its picture yet.
        if (std::exchange(m_isNew, false))
            m_server.GetInput().Refresh();
    });
    m_map.Connect(surface->surface->events.map, [this](void*) {
        Arrange();
        if (TakesKeyboardExclusively())
            m_server.FocusLayer(this);
        m_isNew = true;
    });
    m_unmap.Connect(surface->surface->events.unmap, [this](void*) {
        m_server.LayerUnmapped(this);
        Arrange();
    });
    m_newPopup.Connect(surface->events.new_popup, [this](void* data) { new Popup(m_server, static_cast<wlr_xdg_popup*>(data)); });
    m_destroy.Connect(surface->events.destroy, [this](void*) { m_server.RemoveLayerSurface(this); });
}

LayerSurface::~LayerSurface()
{
    if (m_popups)
        wlr_scene_node_destroy(&m_popups->node);
    m_surface->surface->data = nullptr;
    m_surface->data = nullptr;
}

void LayerSurface::PlacePopups()
{
    if (!m_popups)
        return;
    auto const layer = m_surface->initialized ? m_surface->current.layer : m_surface->pending.layer;
    bool const isBelow = LayerFor(layer) < Layer::Windows;
    wlr_scene_node_reparent(&m_popups->node, isBelow ? m_server.LayerTree(Layer::Menu) : m_scene->tree);
    int x = 0;
    int y = 0;
    if (isBelow)
        wlr_scene_node_coords(&m_scene->tree->node, &x, &y);
    wlr_scene_node_set_position(&m_popups->node, x, y);
}

void LayerSurface::Arrange()
{
    if (m_surface->output && m_surface->output->data)
        static_cast<Output*>(m_surface->output->data)->Arrange();
}

void LayerSurface::Configure(wlr_box const& full, wlr_box& usable)
{
    wlr_scene_layer_surface_v1_configure(m_scene, &full, &usable);
    PlacePopups();
}

bool LayerSurface::WantsKeyboard() const
{
    return m_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
}

bool LayerSurface::TakesKeyboardExclusively() const
{
    return m_surface->current.keyboard_interactive == ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
        && m_surface->current.layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP;
}

}
