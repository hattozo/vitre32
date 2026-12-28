// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

namespace Vitre {

// A panel, a wallpaper or another part of the shell (zwlr_layer_shell_v1).
class LayerSurface final : public SceneOwner {
public:
    LayerSurface(Server&, wlr_layer_surface_v1*);
    ~LayerSurface() override;

    wlr_layer_surface_v1* Handle() const { return m_surface; }
    wlr_scene_tree* Tree() const { return m_scene->tree; }
    void Configure(wlr_box const& full, wlr_box& usable);
    bool WantsKeyboard() const;
    bool TakesKeyboardExclusively() const;

private:
    void Arrange();
    void PlacePopups();

    Server& m_server;
    wlr_layer_surface_v1* m_surface;
    wlr_scene_layer_surface_v1* m_scene;
    // Holds its menus. For those below the windows, this is above them.
    wlr_scene_tree* m_popups;
    WlListener m_popupsDestroy;
    bool m_isNew { false }; // it was mapped with the commit that is going on
    WlListener m_commit;
    WlListener m_map;
    WlListener m_unmap;
    WlListener m_newPopup;
    WlListener m_destroy;
};

}
