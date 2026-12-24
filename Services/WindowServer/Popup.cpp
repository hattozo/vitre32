// SPDX-License-Identifier: BSD-2-Clause
#include "Popup.h"

#include "Output.h"

namespace Vitre32 {

Popup::Popup(Server& server, wlr_xdg_popup* popup)
    : m_server(server)
    , m_popup(popup)
{
    if (auto* parent = static_cast<wlr_scene_tree*>(popup->parent ? popup->parent->data : nullptr))
        popup->base->surface->data = wlr_scene_xdg_surface_create(parent, popup->base);

    m_commit.Connect(popup->base->surface->events.commit, [this](void*) {
        if (!m_popup->base->initial_commit) {
            UpdateShadow();
            return;
        }
        KeepOnOutput();
        wlr_xdg_surface_schedule_configure(m_popup->base);
    });
    m_reposition.Connect(popup->events.reposition, [this](void*) { KeepOnOutput(); });
    m_destroy.Connect(popup->events.destroy, [this](void*) { delete this; });
}

void Popup::UpdateShadow()
{
    auto* tree = static_cast<wlr_scene_tree*>(m_popup->base->surface->data);
    auto const& geometry = m_popup->base->geometry;
    auto const& surface = m_popup->base->surface->current;
    // A surface larger than its geometry already has a shadow of its own.
    // Menus take the input, which tooltips don't.
    auto const* images = m_server.Shadows(m_popup->seat ? Server::ShadowOf::Menu : Server::ShadowOf::Tooltip);
    if (!tree || !images || geometry.width != surface.width || geometry.height != surface.height) {
        m_shadow.reset();
        return;
    }
    if (!m_shadow)
        m_shadow = std::make_unique<Shadow>(tree);
    m_shadow->Update(images->For(false), { 0, 0, geometry.width, geometry.height });
}

void Popup::KeepOnOutput()
{
    // Find the window or panel at the root: positions are relative to it.
    auto* tree = static_cast<wlr_scene_tree*>(m_popup->base->surface->data);
    while (tree && !tree->node.data)
        tree = tree->node.parent;
    if (!tree)
        return;
    int x = 0;
    int y = 0;
    wlr_scene_node_coords(&tree->node, &x, &y);
    auto const* output = m_server.OutputAt(x + m_popup->current.geometry.x, y + m_popup->current.geometry.y);
    if (!output)
        output = m_server.OutputUnderCursor();
    if (!output)
        return;
    auto box = output->Area();
    box.x -= x;
    box.y -= y;
    wlr_xdg_popup_unconstrain_from_box(m_popup, &box);
}

}
