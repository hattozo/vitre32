// SPDX-License-Identifier: BSD-2-Clause
#include "MessageSounds.h"

#include <LibVitreCore/XdgPaths.h>

#include <cairo.h>
#include <drm_fourcc.h>

#include <algorithm>
#include <random>

namespace Vitre {

static constexpr int s_size = 32;
// Where message boxes have their icon: at the left, at any height
static constexpr int s_width = 80;
static constexpr int s_height = 400;

void MessageSounds::Load()
{
    m_loaded = true;
    auto const theme = "Icons/Vitre32-" + XdgPaths::Edition() + "/32x32/";
    for (auto const& [name, event] : { std::pair { "dialog-question", "SystemQuestion" }, { "dialog-error", "SystemHand" },
             { "dialog-warning", "SystemExclamation" }, { "dialog-information", "SystemAsterisk" } }) {
        auto const path = XdgPaths::FindResource(theme + name + ".png");
        if (!path)
            continue;
        auto* image = cairo_image_surface_create_from_png(path->c_str());
        Icon icon { event, {} };
        if (cairo_surface_status(image) == CAIRO_STATUS_SUCCESS && cairo_image_surface_get_format(image) == CAIRO_FORMAT_ARGB32
            && cairo_image_surface_get_width(image) == s_size && cairo_image_surface_get_height(image) == s_size) {
            auto const* data = cairo_image_surface_get_data(image);
            int const stride = cairo_image_surface_get_stride(image);
            for (int y = 0; y < s_size; ++y) {
                auto const* row = reinterpret_cast<std::uint32_t const*>(data + y * stride);
                for (int x = 0; x < s_size; ++x) {
                    if (row[x] >> 24 == 0xff)
                        icon.pixels.push_back({ x, y, row[x] & 0xffffff });
                }
            }
        }
        cairo_surface_destroy(image);
        // Neighbours often have the same color, and say little.
        std::shuffle(icon.pixels.begin(), icon.pixels.end(), std::minstd_rand(1));
        if (icon.pixels.size() >= 100)
            m_icons.push_back(std::move(icon));
    }
}

char const* MessageSounds::EventFor(std::span<std::uint32_t const> pixels, int width, int height)
{
    if (!m_loaded)
        Load();
    for (auto const& icon : m_icons) {
        for (int top = 0; top + s_size <= height; ++top) {
            for (int left = 0; left + s_size <= width; ++left) {
                if (std::all_of(icon.pixels.begin(), icon.pixels.end(), [&](auto const& pixel) {
                        return (pixels[std::size_t(top + pixel.y) * std::size_t(width) + std::size_t(left + pixel.x)] & 0xffffff) == pixel.color;
                    }))
                    return icon.event;
            }
        }
    }
    return nullptr;
}

char const* MessageSounds::EventFor(wlr_renderer* renderer, wlr_surface* surface)
{
    if (!m_loaded)
        Load();
    auto* texture = m_icons.empty() || !renderer ? nullptr : wlr_surface_get_texture(surface);
    if (!texture)
        return nullptr;
    int const width = std::min(int(texture->width), s_width);
    int const height = std::min(int(texture->height), s_height);
    auto const preferred = wlr_texture_preferred_read_format(texture);
    bool const swapped = preferred == DRM_FORMAT_ABGR8888 || preferred == DRM_FORMAT_XBGR8888;
    std::vector<std::uint32_t> pixels(std::size_t(width) * std::size_t(height));
    wlr_texture_read_pixels_options const options {
        .data = pixels.data(),
        .format = swapped ? preferred : DRM_FORMAT_XRGB8888,
        .stride = std::uint32_t(width) * 4,
        .dst_x = 0,
        .dst_y = 0,
        .src_box = { 0, 0, width, height },
    };
    if (!wlr_texture_read_pixels(texture, &options))
        return nullptr;
    if (swapped) {
        for (auto& pixel : pixels)
            pixel = (pixel & 0xff00) | (pixel & 0xff) << 16 | (pixel >> 16 & 0xff);
    }
    return EventFor(pixels, width, height);
}

}
