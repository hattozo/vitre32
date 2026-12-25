// SPDX-License-Identifier: BSD-2-Clause
#include "Shadow.h"

#include "PixelBuffer.h"

#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cairo.h>
#include <cstring>

namespace Vitre {

bool ShadowImages::Read(char const* name, Image& image)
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
    if (!Read("Shadows/Dark.png", images->m_dark) || !Read("Shadows/Light.png", images->m_light)) {
        wlr_log(WLR_ERROR, "Could not load the shadow images");
        return nullptr;
    }
    return images;
}

std::unique_ptr<ShadowImages> ShadowImages::OfXp()
{
    // Measured: a rectangle that is moved by four pixels, half black, whose
    // edges take four pixels to fade
    static constexpr int s_cell = 9;
    static constexpr double s_fade[] = { 0.88, 0.66, 0.34, 0.11 };
    auto const rise = [](int at) { return at < 4 ? 0.0 : at < 8 ? s_fade[7 - at] : 1.0; };
    auto const fall = [](int at) { return at < 4 ? s_fade[at] : 0.0; };
    auto images = std::make_unique<ShadowImages>();
    auto& image = images->m_dark;
    image.cell = s_cell;
    image.pixels.assign(std::size_t(s_cell) * s_cell * 16, 0);
    for (int column = 1; column < 8; ++column) {
        for (int y = 0; y < s_cell; ++y) {
            for (int x = 0; x < s_cell; ++x) {
                bool const isBelow = column < 5; // or to the right
                double const along = isBelow ? (column == 1 ? rise(x) : column == 4 ? fall(x) : 1.0) : (column == 5 ? rise(y) : 1.0);
                double const away = fall(isBelow ? y : x);
                image.pixels[std::size_t(((s_cell + y) * 8 + column) * s_cell + x)] = std::uint32_t(0.5 * along * away * 255 + 0.5) << 24;
            }
        }
    }
    images->m_light = image;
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

void Shadow::Update(ShadowImages::Image const& image, Rect const& around)
{
    if (m_image == &image && m_rect == around)
        return;
    bool const redraw = m_image != &image || m_rect.width != around.width || m_rect.height != around.height;
    m_image = &image;
    m_rect = around;
    wlr_scene_node_set_position(&m_tree->node, around.x, around.y);
    if (!redraw)
        return;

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
