// SPDX-License-Identifier: BSD-2-Clause
#include "Shadow.h"

#include "PixelBuffer.h"

#include <LibSereneCore/XdgPaths.h>

#include <algorithm>
#include <cairo.h>
#include <cstring>

namespace Serene {

static bool LoadImage(char const* name, ShadowImages::Image& image)
{
    auto const path = XdgPaths::FindResource(name);
    if (!path)
        return false;
    auto* file = cairo_image_surface_create_from_png(path->c_str());
    int const width = cairo_image_surface_get_width(file);
    int const height = cairo_image_surface_get_height(file);
    bool const ok = cairo_surface_status(file) == CAIRO_STATUS_SUCCESS && height >= 2 && height % 2 == 0 && width == height * 4;
    if (ok) {
        image.cell = height / 2;
        image.pixels.assign(std::size_t(width) * std::size_t(height), 0);
        // Paint a copy, which converts deep color files to 8 bits.
        auto* copy = cairo_image_surface_create_for_data(
            reinterpret_cast<unsigned char*>(image.pixels.data()), CAIRO_FORMAT_ARGB32, width, height, width * 4);
        auto* cairo = cairo_create(copy);
        cairo_set_source_surface(cairo, file, 0, 0);
        cairo_paint(cairo);
        cairo_destroy(cairo);
        cairo_surface_destroy(copy);
    }
    cairo_surface_destroy(file);
    return ok;
}

std::unique_ptr<ShadowImages> ShadowImages::Load()
{
    auto images = std::make_unique<ShadowImages>();
    if (!LoadImage("Shadows/Dark.png", images->m_dark) || !LoadImage("Shadows/Light.png", images->m_light)) {
        wlr_log(WLR_ERROR, "Could not load the shadow images");
        return nullptr;
    }
    return images;
}

Shadow::Shadow(wlr_scene_tree* parent)
    : m_tree(wlr_scene_tree_create(parent))
{
    wlr_scene_node_lower_to_bottom(&m_tree->node);
    for (auto& strip : m_strips) {
        strip = wlr_scene_buffer_create(m_tree, nullptr);
        strip->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    }
}

Shadow::~Shadow() { wlr_scene_node_destroy(&m_tree->node); }

void Shadow::Update(ShadowImages const& images, Rect const& around, bool strong)
{
    if (m_images == &images && m_rect == around && m_strong == strong)
        return;
    bool const redraw = m_images != &images || m_strong != strong || m_rect.width != around.width || m_rect.height != around.height;
    m_images = &images;
    m_rect = around;
    m_strong = strong;
    wlr_scene_node_set_position(&m_tree->node, around.x, around.y);
    if (!redraw)
        return;

    auto const& image = images.For(strong);
    int const cell = image.cell;
    int const width = around.width + 2 * cell;
    int const height = around.height;

    for (int row = 0; row < 2; ++row) {
        auto* strip = m_strips[std::size_t(row)];
        SetPixels(strip, width, cell, [&](std::uint32_t* pixels) {
            int const corner = std::min(width / 2, 2 * cell);
            for (int y = 0; y < cell; ++y) {
                for (int x = 0; x < width; ++x) {
                    int column = 2 * cell + (x - corner) % cell; // the repeated middle
                    if (x < corner)
                        column = x;
                    else if (x >= width - corner)
                        column = 5 * cell - (width - x);
                    pixels[y * width + x] = image.At(column / cell, row, column % cell, y);
                }
            }
        });
        wlr_scene_node_set_position(&strip->node, -cell, row == 0 ? -cell : height);

        auto* side = m_strips[std::size_t(row + 2)];
        SetPixels(side, cell, height, [&](std::uint32_t* pixels) {
            int const end = std::min(height / 2, cell);
            for (int y = 0; y < height; ++y) {
                int column = 6;
                int from = std::max(0, y - end) % cell;
                if (y < end) {
                    column = 5;
                    from = y;
                } else if (y >= height - end) {
                    column = 7;
                    from = cell - (height - y);
                }
                for (int x = 0; x < cell; ++x)
                    pixels[y * cell + x] = image.At(column, row, x, from);
            }
        });
        wlr_scene_node_set_position(&side->node, row == 0 ? -cell : around.width, 0);
    }
}

}
