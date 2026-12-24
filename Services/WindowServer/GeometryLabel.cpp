// SPDX-License-Identifier: BSD-2-Clause
#include "GeometryLabel.h"

#include "Output.h"
#include "PixelBuffer.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>

namespace Vitre {

// The space around the text, with the border.
static constexpr int s_paddingX = 4;
static constexpr int s_paddingY = 2;

GeometryLabel::GeometryLabel(Server const& server)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Overlay)))
    , m_buffer(wlr_scene_buffer_create(m_tree, nullptr))
{
    m_buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
}

GeometryLabel::~GeometryLabel()
{
    wlr_scene_node_destroy(&m_tree->node);
}

void GeometryLabel::Update(wlr_box const& content, wlr_box const& outer, bool force)
{
    auto text = '[' + std::to_string(content.x) + ',' + std::to_string(content.y) + ' ' + std::to_string(content.width) + 'x'
        + std::to_string(content.height) + ']';
    if (force || text != m_text) {
        m_text = std::move(text);
        Draw();
    }

    int x = outer.x + (outer.width - m_width) / 2;
    int y = outer.y + (outer.height - m_height) / 2;
    // The last edge wins, should it not fit.
    if (auto const* output = m_server.OutputUnderCursor()) {
        auto const area = output->UsableArea();
        x = std::min(std::max(x, area.x), area.x + area.width - m_width);
        y = std::min(std::max(y, area.y), area.y + area.height - m_height);
    }
    wlr_scene_node_set_position(&m_tree->node, x, y);
}

void GeometryLabel::Draw()
{
    auto const& theme = m_server.CurrentTheme();
    auto const& font = m_server.MenuText();
    int const textWidth = font.Measure(m_text);
    int const textHeight = font.Height();
    m_width = textWidth + 2 * s_paddingX;
    m_height = textHeight + 2 * s_paddingY;
    SetPixels(m_buffer, m_width, m_height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, m_width, m_height, m_width);
        StylePainter::DrawToolTip(canvas, { 0, 0, m_width, m_height }, theme);
        font.Draw(pixels, m_width, m_height, { s_paddingX, s_paddingY, textWidth, textHeight }, m_text, theme[ColorRole::InfoText]);
    });
}

}
