// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"
#include "Shadow.h"

#include <LibVitreTheme/StylePainter.h>

namespace Vitre {

// A menu that the compositor itself draws, such as a titlebar's.
class PopupMenu final : public SceneOwner {
public:
    wlr_scene_tree* Tree() const { return m_tree; }
    wlr_scene_buffer* Buffer() const { return m_buffer; }
    wlr_box const& Box() const { return m_box; }
    struct Item {
        std::string label; // empty for a separator
        std::function<void()> action;
        bool enabled { true };
        char const* icon { nullptr }; // of the icon theme
        std::optional<bool> checked {}; // instead of an icon
        std::optional<PixelGlyph> glyph {}; // the same
    };

    // Opens at (x, y), or as close as `area` allows.
    PopupMenu(wlr_scene_tree* parent, std::vector<Item>, int x, int y, wlr_box const& area, Server&);
    ~PopupMenu() override;

    bool Contains(double x, double y) const;
    void Hover(double x, double y);
    void MoveSelection(int direction);
    // The selected item's action, or an empty function.
    std::function<void()> SelectedAction() const;
    Rect SelectedItem() const { return m_selected < 0 ? Rect {} : ItemRect(m_selected); }

private:
    int HeightOf(Item const&) const;
    void Select(int);
    void Draw();
    Rect ItemRect(int index) const;

    std::vector<Item> m_items;
    Theme m_theme;
    TextRenderer const& m_text;
    WindowIcons& m_icons;
    wlr_scene_tree* m_tree;
    std::unique_ptr<Shadow> m_shadow;
    wlr_scene_buffer* m_buffer;
    wlr_box m_box {};
    int m_selected { -1 };
};

}
