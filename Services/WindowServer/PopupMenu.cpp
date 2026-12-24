// SPDX-License-Identifier: BSD-2-Clause
#include "PopupMenu.h"

#include "PixelBuffer.h"

#include <LibVitre32Theme/BevelPainter.h>

#include <algorithm>

namespace Vitre32 {

// The same measures as Vitre32Style's menus.
static constexpr int s_frame = 2;
static constexpr int s_stripe = 24;
static constexpr int s_itemHeight = 22;
static constexpr int s_separatorHeight = 8;

static int HeightOf(PopupMenu::Item const& item) { return item.label.empty() ? s_separatorHeight : s_itemHeight; }

PopupMenu::PopupMenu(wlr_scene_tree* parent, std::vector<Item> items, int x, int y, wlr_box const& area, Server& server)
    : m_items(std::move(items))
    , m_theme(server.CurrentTheme())
    , m_text(server.MenuText())
    , m_icons(server.Icons())
    , m_tree(wlr_scene_tree_create(parent))
    , m_buffer(wlr_scene_buffer_create(m_tree, nullptr))
{
    int widest = 0;
    int height = 2 * s_frame;
    for (auto const& item : m_items) {
        widest = std::max(widest, m_text.Measure(item.label));
        height += HeightOf(item);
    }
    int const width = 2 * s_frame + s_stripe + 6 + widest + 28;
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
    int y = s_frame;
    for (int i = 0; i < index; ++i)
        y += HeightOf(m_items[std::size_t(i)]);
    return { s_frame, y, m_box.width - 2 * s_frame, HeightOf(m_items[std::size_t(index)]) };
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
        canvas.FillRect({ 0, 0, width, height }, Color::FromRgb(0));
        canvas.FillRect({ 1, 1, width - 2, height - 2 }, m_theme[R::MenuBase]);
        canvas.FillRect({ s_frame, s_frame, s_stripe, height - 2 * s_frame }, m_theme[R::MenuStripe]);
        for (int i = 0; i < int(m_items.size()); ++i) {
            auto const& item = m_items[std::size_t(i)];
            auto const rect = ItemRect(i);
            if (item.label.empty()) {
                int const left = rect.x + s_stripe + 4;
                canvas.FillRect({ left, rect.y + 3, rect.Right() - 4 - left, 1 }, m_theme[R::ThreedShadow1]);
                canvas.FillRect({ left, rect.y + 4, rect.Right() - 4 - left, 1 }, m_theme[R::ThreedHighlight]);
                continue;
            }
            bool const selected = i == m_selected;
            if (selected) {
                canvas.FillRect(rect, m_theme[R::MenuSelection].Darkened());
                canvas.FillRect(rect.Shrunken(1), m_theme[R::MenuSelection]);
            }
            if (item.checked) {
                BevelPainter::DrawCheckBox(canvas, { rect.x + 5, rect.y + (rect.height - 13) / 2, 13, 13 }, m_theme, *item.checked, item.enabled, false);
            } else if (auto const* icon = item.icon && item.enabled ? m_icons.Named(item.icon) : nullptr) {
                BlendIcon(pixels, width, height, { rect.x + 3, rect.y + (rect.height - WindowIcons::Size) / 2, WindowIcons::Size, WindowIcons::Size }, *icon);
            }
            auto const color = m_theme[!item.enabled ? R::DisabledTextFront : selected ? R::MenuSelectionText : R::MenuBaseText];
            // Measured widths can be a pixel short of what drawing needs.
            m_text.Draw(pixels, width, height, { rect.x + s_stripe + 6, rect.y, rect.width - s_stripe - 8, rect.height }, item.label, color);
        }
    });
}

}
