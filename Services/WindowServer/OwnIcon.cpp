// SPDX-License-Identifier: BSD-2-Clause
#include "OwnIcon.h"

#include <algorithm>
#include <cairo.h>

namespace Vitre {

static constexpr std::uint32_t s_largest = 256;
static constexpr std::size_t s_most = 12;

OwnIcon::OwnIcon(std::span<std::uint32_t const> property)
{
    while (property.size() > 2 && m_pictures.size() < s_most) {
        auto const width = property[0];
        auto const height = property[1];
        property = property.subspan(2);
        if (width == 0 || height == 0 || width > 4096 || height > 4096 || std::size_t(width) * height > property.size())
            break;
        auto const count = std::size_t(width) * height;
        if (width <= s_largest && height <= s_largest) {
            Picture picture { int(width), int(height), std::vector<std::uint32_t>(count) };
            std::transform(property.begin(), property.begin() + std::ptrdiff_t(count), picture.pixels.begin(), [](std::uint32_t pixel) {
                std::uint32_t const alpha = pixel >> 24;
                std::uint32_t mixed = alpha << 24;
                for (int shift = 0; shift < 24; shift += 8)
                    mixed |= ((pixel >> shift & 255) * alpha + 127) / 255 << shift;
                return mixed;
            });
            // Some have nothing in them.
            if (std::ranges::any_of(picture.pixels, [](auto pixel) { return pixel >> 24; }))
                m_pictures.push_back(std::move(picture));
        }
        property = property.subspan(count);
    }
    std::ranges::stable_sort(m_pictures, {}, [](Picture const& picture) { return std::max(picture.width, picture.height); });
}

std::vector<std::uint32_t> OwnIcon::At(int size) const
{
    if (m_pictures.empty())
        return {};
    auto const enough = std::ranges::find_if(m_pictures, [size](Picture const& picture) { return std::max(picture.width, picture.height) >= size; });
    auto from = enough == m_pictures.end() ? m_pictures.back() : *enough;
    if (from.width == size && from.height == size)
        return from.pixels;
    std::vector<std::uint32_t> pixels(std::size_t(size) * std::size_t(size));
    auto* source = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(from.pixels.data()), CAIRO_FORMAT_ARGB32, from.width, from.height, from.width * 4);
    auto* target = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels.data()), CAIRO_FORMAT_ARGB32, size, size, size * 4);
    auto* cairo = cairo_create(target);
    double const scale = double(size) / std::max(from.width, from.height);
    cairo_translate(cairo, (size - from.width * scale) / 2, (size - from.height * scale) / 2);
    cairo_scale(cairo, scale, scale);
    cairo_set_source_surface(cairo, source, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cairo), CAIRO_FILTER_GOOD);
    cairo_paint(cairo);
    cairo_destroy(cairo);
    cairo_surface_destroy(target);
    cairo_surface_destroy(source);
    return pixels;
}

}
