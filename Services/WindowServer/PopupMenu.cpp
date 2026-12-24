// SPDX-License-Identifier: BSD-2-Clause
#include "PopupMenu.h"

#include "PixelBuffer.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>

namespace Vitre {

using namespace StylePainter;

int PopupMenu::HeightOf(Item const& item) const { return item.label.empty() ? MenuSeparatorHeight : MenuItemHeight(m_text.Height()); }

PopupMenu::PopupMenu(wlr_scene_tree* parent, std::vector<Item> items, int x, int y, wlr_box const& area, Server& server)
    : m_items(std::move(items))
    , m_theme(server.CurrentTheme())
    , m_text(server.MenuText())
    , m_icons(server.Icons())
    , m_tree(wlr_scene_tree_create(parent))
    , m_buffer(wlr_scene_buffer_create(m_tree, nullptr))
{
    int widest = 0;
    int height = 2 * MenuFrame;
    for (auto const& item : m_items) {
        widest = std::max(widest, m_text.Measure(item.label));
        height += HeightOf(item);
    }
    int const width = 2 * MenuFrame + MenuCheckWidth + widest + 1 + MenuEndWidth;
    m_box = { std::max(area.x, std::min(x, area.x + area.width - width)),
        std::max(area.y, std::min(y, area.y + area.height - height)), width, height };
    m_tree->node.data = this;
    wlr_scene_node_set_position(&m_tree->node, m_box.x, m_box.y);
    if (server.Shadows(Server::ShadowOf::Menu)) {
        m_shadow = std::make_unique<Shadow>(m_tree);
        m_shadow->Update(server.Shadows(Server::ShadowOf::Menu)->For(false), { 0, 0, width, height });
    }
    Draw();
}

PopupMenu::~PopupMenu()
{
    m_shadow.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

Rect PopupMenu::ItemRect(int index) const
{
    int y = MenuFrame;
    for (int i = 0; i < index; ++i)
        y += HeightOf(m_items[std::size_t(i)]);
    return { MenuFrame, y, m_box.width - 2 * MenuFrame, HeightOf(m_items[std::size_t(index)]) };
}

bool PopupMenu::Contains(double x, double y) const { return wlr_box_contains_point(&m_box, x, y); }

void PopupMenu::Hover(double x, double y)
{
    for (int i = 0; i < int(m_items.size()); ++i) {
        auto const rect = ItemRect(i).Translated(m_box.x, m_box.y);
        if (x >= rect.x && x < rect.Right() && y >= rect.y && y < rect.Bottom()) {
            Select(i);
            return;
        }
    }
    Select(-1);
}

void PopupMenu::Select(int index)
{
    if (index >= 0 && (m_items[std::size_t(index)].label.empty() || !m_items[std::size_t(index)].enabled))
        index = -1;
    if (index == m_selected)
        return;
    m_selected = index;
    Draw();
}

void PopupMenu::MoveSelection(int direction)
{
    int const count = int(m_items.size());
    int index = m_selected < 0 && direction < 0 ? 0 : m_selected;
    for (int i = 0; i < count; ++i) {
        index = (index + direction + count) % count;
        auto const& item = m_items[std::size_t(index)];
        if (!item.label.empty() && item.enabled) {
            Select(index);
            return;
        }
    }
}

std::function<void()> PopupMenu::SelectedAction() const
{
    return m_selected < 0 ? std::function<void()> {} : m_items[std::size_t(m_selected)].action;
}

void PopupMenu::Draw()
{
    using R = ColorRole;
    int const width = m_box.width;
    int const height = m_box.height;
    SetPixels(m_buffer, width, height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, width, height, width);
        DrawMenuPanel(canvas, { 0, 0, width, height }, m_theme);
        for (int i = 0; i < int(m_items.size()); ++i) {
            auto const& item = m_items[std::size_t(i)];
            auto const rect = ItemRect(i);
            if (item.label.empty()) {
                DrawMenuSeparator(canvas, rect, m_theme);
                continue;
            }
            bool const selected = i == m_selected;
            if (selected)
                DrawMenuSelection(canvas, rect, m_theme);
            auto const color = m_theme[!item.enabled ? R::GrayText : selected ? R::HilightText : R::MenuText];
            Rect const mark { rect.x + 2, rect.y, 16, rect.height };
            if (item.checked.value_or(false))
                DrawPixelGlyph(canvas, mark, PixelGlyph::CheckMark, color);
            else if (item.glyph)
                DrawPixelGlyph(canvas, mark, *item.glyph, color);
            else if (auto const* icon = item.icon && item.enabled ? m_icons.Named(item.icon) : nullptr)
                BlendIcon(pixels, width, height, { mark.x, rect.y + (rect.height - WindowIcons::Size) / 2, WindowIcons::Size, WindowIcons::Size }, *icon);
            // Measured widths can be a pixel short of what drawing needs.
            Rect const text { rect.x + MenuCheckWidth, rect.y, rect.width - MenuCheckWidth - 2, rect.height };
            if (!item.enabled)
                m_text.Draw(pixels, width, height, text.Translated(1, 1), item.label, m_theme[R::ButtonHilight]);
            m_text.Draw(pixels, width, height, text, item.label, color);
        }
    });
}

}
