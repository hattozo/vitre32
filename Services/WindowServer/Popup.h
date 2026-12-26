// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"
#include "Shadow.h"

#include <chrono>

namespace Vitre {

// A client's menu, tooltip or the like. Deletes itself with its xdg_popup.
class Popup {
public:
    Popup(Server&, wlr_xdg_popup*);

    // The one of a surface, if it is a popup.
    static Popup* For(wlr_surface*);
    enum class Effect { AsMenus, Dropdown, Rise, None };
    void SetEffect(Effect effect) { m_effect = effect; }
    // Where the chosen item is, right before the menu closes.
    void SetChoice(wlr_box const& item);
    // Null without a parent. It begins at the corner of the geometry.
    wlr_scene_tree* Tree() const { return static_cast<wlr_scene_tree*>(m_popup->base->surface->data); }
    wlr_box Geometry() const { return m_popup->base->geometry; } // within the surface

private:
    ~Popup() = default;
    void KeepOnOutput();
    void UpdateShadow();
    wlr_box AreaInTree() const;
    void Mapped();

    Server& m_server;
    wlr_xdg_popup* m_popup;
    std::unique_ptr<Shadow> m_shadow;
    Effect m_effect { Effect::AsMenus };
    wlr_box m_choice {};
    std::chrono::steady_clock::time_point m_choiceTime {};
    WlListener m_map;
    WlListener m_unmap;
    WlListener m_commit;
    WlListener m_reposition;
    WlListener m_destroy;
};

}
