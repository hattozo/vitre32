// SPDX-License-Identifier: BSD-2-Clause
#include "LayerSurface.h"

#include "Output.h"
#include "Popup.h"

namespace Vitre32 {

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
{
    m_scene->tree->node.data = this;
    surface->surface->data = m_scene->tree; // the parent for popups

    m_commit.Connect(surface->surface->events.commit, [this](void*) {
        auto const& state = m_surface->current;
        if (state.committed & WLR_LAYER_SURFACE_V1_STATE_LAYER)
            wlr_scene_node_reparent(&m_scene->tree->node, m_server.LayerTree(LayerFor(state.layer)));
        if (m_surface->initial_commit || state.committed)
            Arrange();
    });
    m_map.Connect(surface->surface->events.map, [this](void*) {
        Arrange();
        if (TakesKeyboardExclusively())
            m_server.FocusLayer(this);
    });
    m_unmap.Connect(surface->surface->events.unmap, [this](void*) {
        m_server.LayerUnmapped(this);
        Arrange();
    });
    m_newPopup.Connect(surface->events.new_popup, [this](void* data) { new Popup(m_server, static_cast<wlr_xdg_popup*>(data)); });
    m_destroy.Connect(surface->events.destroy, [this](void*) { m_server.RemoveLayerSurface(this); });
}

LayerSurface::~LayerSurface() { m_surface->surface->data = nullptr; }

void LayerSurface::Arrange()
{
    if (m_surface->output && m_surface->output->data)
        static_cast<Output*>(m_surface->output->data)->Arrange();
}

void LayerSurface::Configure(wlr_box const& full, wlr_box& usable)
{
    wlr_scene_layer_surface_v1_configure(m_scene, &full, &usable);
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
