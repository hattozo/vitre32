// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"
#include "Shadow.h"
#include "Switcher.h"

namespace Vitre {

// The window for Alt+Tab, as in Windows 2000: the icons of all windows, a
// frame around the chosen one, and its title below. Nothing else changes until
// the user lets go of Alt.
class WindowSwitcher final : public Switcher {
public:
    // The windows with the most recently used one first. Not empty.
    WindowSwitcher(Server&, std::vector<Toplevel*>, wlr_box const& screen);
    ~WindowSwitcher() override;
    WindowSwitcher(WindowSwitcher const&) = delete;
    WindowSwitcher& operator=(WindowSwitcher const&) = delete;

    std::uint32_t Modifier() const override { return WLR_MODIFIER_ALT; }
    void Move(int direction) override;
    Toplevel* Selected() const override { return m_windows[std::size_t(m_selected)]; }
    bool Remove(Toplevel*) override;

private:
    void Draw();

    Server& m_server;
    std::vector<Toplevel*> m_windows;
    wlr_box m_screen;
    int m_selected { 0 };
    wlr_scene_tree* m_tree;
    std::unique_ptr<Shadow> m_shadow;
    wlr_scene_buffer* m_buffer;
};

}
