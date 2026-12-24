// SPDX-License-Identifier: BSD-2-Clause
#include "GeometryLabel.h"

#include "Output.h"
#include "PixelBuffer.h"

#include <LibVitre32Theme/BevelPainter.h>

#include <algorithm>

namespace Vitre32 {

// SerenityOS's measures.
static constexpr int s_plainFrame = 5;
static constexpr int s_paddingX = 8;
static constexpr int s_paddingY = 5;
// Tools/ConvertSerenityFont.py adds these to the height of SerenityOS's fonts.
static constexpr int s_extraAscent = 1;
static constexpr int s_extraDescent = 2;

GeometryLabel::GeometryLabel(Server const& server)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Overlay)))
    , m_buffer(wlr_scene_buffer_create(m_tree, nullptr))
{
    m_buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
}

GeometryLabel::~GeometryLabel()
{
    m_frame.reset();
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
    auto const* image = m_server.OverlayFrame();
    int const border = image ? image->cell : s_plainFrame;
    int const textWidth = font.Measure(m_text);
    int const contentWidth = textWidth + 2 * s_paddingX;
    int const textHeight = font.Height();
    int const textY = s_paddingY - s_extraAscent;
    int const contentHeight = textY + textHeight - s_extraDescent + s_paddingY;
    m_width = contentWidth + 2 * border;
    m_height = contentHeight + 2 * border;

    if (image) {
        // The image has the frame and the shadow around it. Its innermost
        // pixel is the background.
        if (!m_frame)
            m_frame = std::make_unique<Shadow>(m_tree);
        m_frame->Update(*image, { border, border, contentWidth, contentHeight });
        wlr_scene_node_set_position(&m_buffer->node, border, border);
        SetPixels(m_buffer, contentWidth, contentHeight, [&](std::uint32_t* pixels) {
            std::fill_n(pixels, contentWidth * contentHeight, image->At(1, 0, border - 1, border - 1));
            font.Draw(pixels, contentWidth, contentHeight, { s_paddingX, textY, textWidth, textHeight }, m_text, theme[ColorRole::OverlayText]);
        });
        return;
    }
    m_frame.reset();
    wlr_scene_node_set_position(&m_buffer->node, 0, 0);
    SetPixels(m_buffer, m_width, m_height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, m_width, m_height, m_width);
        Rect const all { 0, 0, m_width, m_height };
        canvas.FillRect(all, theme[ColorRole::OverlayBackground]);
        BevelPainter::DrawWindowFrame(canvas, all, theme);
        font.Draw(pixels, m_width, m_height, { border + s_paddingX, border + textY, textWidth, textHeight }, m_text, theme[ColorRole::OverlayText]);
    });
}

}
