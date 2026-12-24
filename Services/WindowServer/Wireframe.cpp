// SPDX-License-Identifier: BSD-2-Clause
#include "Wireframe.h"

#include "PixelBuffer.h"

#include <algorithm>

namespace Vitre32 {

static constexpr double s_duration = 150; // milliseconds

std::optional<std::uint32_t> ScreenImage::At(int x, int y) const
{
    if (pixels.empty() || !wlr_box_contains_point(&area, x, y))
        return {};
    int const column = std::min(width - 1, int((x - area.x) * scale));
    int const row = std::min(height - 1, int((y - area.y) * scale));
    return pixels[std::size_t(row) * std::size_t(width) + std::size_t(column)];
}

Wireframe::Wireframe(Server const& server, wlr_box const& from, wlr_box const& to)
    : m_server(server)
    , m_from(from)
    , m_to(to)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Overlay)))
{
    for (auto& line : m_lines) {
        line = wlr_scene_buffer_create(m_tree, nullptr);
        line->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    }
}

Wireframe::~Wireframe() { wlr_scene_node_destroy(&m_tree->node); }

bool Wireframe::Update(double milliseconds, std::vector<ScreenImage> const& behind)
{
    double const progress = std::min(milliseconds / s_duration, 1.0);
    auto const between = [&](int from, int to) { return from + int((to - from) * progress); };
    wlr_box const box {
        between(m_from.x, m_to.x),
        between(m_from.y, m_to.y),
        std::max(2, between(m_from.width, m_to.width)),
        std::max(2, between(m_from.height, m_to.height)),
    };
    // Only for pixels that are not on any screen, or could not be read.
    auto const desktop = m_server.CurrentTheme()[ColorRole::DesktopBackground];
    auto const fallback = std::uint32_t(desktop.r) << 16 | std::uint32_t(desktop.g) << 8 | desktop.b;

    wlr_box const lines[] = {
        { box.x, box.y, box.width, 1 },
        { box.x, box.y + box.height - 1, box.width, 1 },
        { box.x, box.y + 1, 1, box.height - 2 },
        { box.x + box.width - 1, box.y + 1, 1, box.height - 2 },
    };
    for (std::size_t i = 0; i < m_lines.size(); ++i) {
        auto const& line = lines[i];
        SetPixels(m_lines[i], line.width, line.height, [&](std::uint32_t* pixels) {
            for (int n = 0; n < line.width * line.height; ++n) {
                int const x = line.x + (line.height == 1 ? n : 0);
                int const y = line.y + (line.height == 1 ? 0 : n);
                auto color = fallback;
                for (auto const& image : behind) {
                    if (auto const pixel = image.At(x, y)) {
                        color = *pixel;
                        break;
                    }
                }
                pixels[n] = 0xff000000 | (~color & 0xffffff);
            }
        });
        wlr_scene_node_set_position(&m_lines[i]->node, line.x, line.y);
    }
    return progress < 1;
}

}
