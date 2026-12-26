// SPDX-License-Identifier: BSD-2-Clause
#include "Popup.h"

#include "Output.h"
#include "PopupEffects.h"
#include "ShellProtocol.h"

namespace Vitre {

Popup::Popup(Server& server, wlr_xdg_popup* popup)
    : m_server(server)
    , m_popup(popup)
{
    popup->base->data = this;
    // Before the scene listens, which hides it right away.
    m_unmap.Connect(popup->base->surface->events.unmap, [this](void*) {
        if (auto* tree = Tree(); tree && m_effect == Effect::Rise)
            m_server.Effects().Sink(tree, AreaInTree());
        else if (tree && m_effect == Effect::AsMenus)
        {
            // It counts from the corner of the surface.
            auto item = m_choice;
            item.x -= m_popup->base->geometry.x;
            item.y -= m_popup->base->geometry.y;
            bool const isRecent = std::chrono::steady_clock::now() - m_choiceTime < std::chrono::milliseconds(500);
            m_server.Effects().Vanish(&tree->node, isRecent ? item : wlr_box {});
        }
    });
    if (auto* parent = static_cast<wlr_scene_tree*>(popup->parent ? popup->parent->data : nullptr))
        popup->base->surface->data = wlr_scene_xdg_surface_create(parent, popup->base);

    m_map.Connect(popup->base->surface->events.map, [this](void*) { Mapped(); });
    m_commit.Connect(popup->base->surface->events.commit, [this](void*) {
        if (!m_popup->base->initial_commit) {
            UpdateShadow();
            if (auto* tree = Tree())
                m_server.Effects().Refresh(&tree->node);
            return;
        }
        KeepOnOutput();
        wlr_xdg_surface_schedule_configure(m_popup->base);
    });
    m_reposition.Connect(popup->events.reposition, [this](void*) { KeepOnOutput(); });
    m_destroy.Connect(popup->events.destroy, [this](void*) { delete this; });
}

Popup* Popup::For(wlr_surface* surface)
{
    auto* popup = surface ? wlr_xdg_popup_try_from_wlr_surface(surface) : nullptr;
    return popup ? static_cast<Popup*>(popup->base->data) : nullptr;
}

void Popup::SetChoice(wlr_box const& item)
{
    m_choice = item;
    m_choiceTime = std::chrono::steady_clock::now();
}

void Popup::Mapped()
{
    auto* tree = Tree();
    if (!tree || m_effect == Effect::None)
        return;
    if (m_effect == Effect::Rise) {
        m_server.Effects().Rise(tree, AreaInTree());
        return;
    }
    // Its first child has the surface.
    wlr_scene_node* content = nullptr;
    wlr_scene_node* child = nullptr;
    wl_list_for_each(child, &tree->children, link)
    {
        if (child->type == WLR_SCENE_NODE_TREE) {
            content = child;
            break;
        }
    }
    if (!content)
        return;
    // A context menu rolls out from the pointer, a submenu to the side, and
    // others away from what they belong to.
    auto const& anchor = m_popup->current.geometry;
    auto const& rules = m_popup->scheduled.rules;
    PopupEffects::Direction direction;
    if (m_popup->parent && wlr_xdg_popup_try_from_wlr_surface(m_popup->parent))
        direction = { anchor.x < rules.anchor_rect.x ? -1 : 1, 0 };
    else
        direction = { rules.anchor_rect.width <= 1 ? (anchor.x < rules.anchor_rect.x ? -1 : 1) : 0, anchor.y < rules.anchor_rect.y ? -1 : 1 };
    if (m_effect == Effect::Dropdown)
        direction.x = 0;
    m_server.Effects().Appear(&tree->node, content, m_popup->base->geometry, direction, m_effect == Effect::Dropdown);
}

wlr_box Popup::AreaInTree() const
{
    auto const& surface = m_popup->base->surface->current;
    return { -m_popup->base->geometry.x, -m_popup->base->geometry.y, surface.width, surface.height };
}

void Popup::UpdateShadow()
{
    auto* tree = static_cast<wlr_scene_tree*>(m_popup->base->surface->data);
    auto const& geometry = m_popup->base->geometry;
    auto const& surface = m_popup->base->surface->current;
    // A surface larger than its geometry already has a shadow of its own.
    // Menus take the input, which tooltips don't.
    auto const* images = m_server.Shadows(m_popup->seat ? Server::ShadowOf::Menu : Server::ShadowOf::Tooltip);
    if (!tree || !images || (m_effect == Effect::Dropdown && m_server.HasXpShadows()) || geometry.width != surface.width || geometry.height != surface.height || m_server.Shell().Effects().WantsGlass(m_popup->base->surface)) {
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
