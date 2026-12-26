// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SceneRenderer.h"
#include "Wlr.h"

#include <LibVitreCore/ConfigFile.h>

#include <memory>
#include <vector>

namespace Vitre {

class Server;

// How menus, tooltips and the like come and go: they fade, or roll out as in
// Windows 98. The menus themselves react to the mouse from the beginning.
class PopupEffects {
public:
    enum class Style { None, Fade, Scroll };

    explicit PopupEffects(Server&);
    ~PopupEffects();
    PopupEffects(PopupEffects const&) = delete;
    PopupEffects& operator=(PopupEffects const&) = delete;

    void Load(ConfigFile const& settings);

    // For Scroll: the directions in which it rolls out. -1 is left or up.
    struct Direction {
        int x { 0 };
        int y { 1 };
    };
    // `node` has just become visible. `content` is the part of it to roll out,
    // a surface tree or a single buffer, and `size` how large that is.
    void Appear(wlr_scene_node* node, wlr_scene_node* content, wlr_box const& size, Direction, bool alwaysScroll = false);
    // It was drawn again, which undoes the effect.
    void Refresh(wlr_scene_node* node);
    // `node` is about to disappear. Menus are gone at once, as in Windows, but
    // the item that was chosen stays for a moment and fades. `item` is relative
    // to the node, and empty if there is none.
    void Vanish(wlr_scene_node* node, wlr_box const& item = {});

    // With glass, for the windows of the taskbar in Windows 7. `area` is all of the
    // popup within its tree.
    void Rise(wlr_scene_tree*, wlr_box const& area);
    void Sink(wlr_scene_tree*, wlr_box const& area); // it is about to disappear

private:
    class Rising;
    class Appearing;
    class Vanishing;
    void Update();

    Server& m_server;
    Style m_style { Style::Fade };
    std::vector<std::unique_ptr<Appearing>> m_appearing;
    std::vector<std::unique_ptr<Vanishing>> m_vanishing;
    std::vector<std::unique_ptr<Rising>> m_rising;
    wl_event_source* m_timer;
};

}
