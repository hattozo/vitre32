// SPDX-License-Identifier: BSD-2-Clause
#include "Canvas.h"

#include <algorithm>

namespace Vitre {

void Canvas::FillDither(Rect const& rect, Color a, Color b)
{
    for (int y = 0; y < rect.height; ++y) {
        for (int x = 0; x < rect.width; ++x)
            FillRect({ rect.x + x, rect.y + y, 1, 1 }, (x + y) % 2 ? b : a);
    }
}

void Canvas::FillHorizontalGradient(Rect const& rect, Color from, Color to)
{
    if (from == to) {
        FillRect(rect, from);
        return;
    }
    // In 16.16 fixed point, which matches Windows' titlebars exactly.
    auto const step = [&](std::uint8_t a, std::uint8_t b) { return (int(b) - int(a)) * 65536 / std::max(1, rect.width); };
    auto const mix = [](std::uint8_t a, int s, int x) { return std::uint8_t((int(a) * 65536 + s * x) >> 16); };
    int const r = step(from.r, to.r);
    int const g = step(from.g, to.g);
    int const b = step(from.b, to.b);
    for (int x = 0; x < rect.width; ++x)
        FillRect({ rect.x + x, rect.y, 1, rect.height }, { mix(from.r, r, x), mix(from.g, g, x), mix(from.b, b, x), from.a });
}

void PixelCanvas::FillRect(Rect const& rect, Color color)
{
    int const left = std::max(rect.x, 0);
    int const top = std::max(rect.y, 0);
    int const right = std::min(rect.Right(), m_width);
    int const bottom = std::min(rect.Bottom(), m_height);
    if (color.a == 0 || left >= right)
        return;

    auto const premultiply = [&](std::uint8_t channel) { return std::uint8_t((channel * color.a + 127) / 255); };
    auto const source = Color { premultiply(color.r), premultiply(color.g), premultiply(color.b), color.a }.ToArgb32();
    for (int y = top; y < bottom; ++y) {
        auto* row = m_pixels + y * m_stride;
        if (color.a == 255) {
            std::fill(row + left, row + right, source);
            continue;
        }
        for (int x = left; x < right; ++x) {
            std::uint32_t result = 0;
            for (int shift = 0; shift < 32; shift += 8) {
                auto const below = (row[x] >> shift & 255) * (255u - color.a);
                result |= std::min(255u, (source >> shift & 255) + (below + 127) / 255) << shift;
            }
            row[x] = result;
        }
    }
}

void PixelCanvas::DrawPixels(Rect const& rect, std::uint32_t const* pixels)
{
    int const left = std::max(rect.x, 0);
    int const right = std::min(rect.Right(), m_width);
    for (int y = std::max(rect.y, 0); y < std::min(rect.Bottom(), m_height); ++y) {
        auto* row = m_pixels + y * m_stride;
        auto const* from = pixels + std::ptrdiff_t(y - rect.y) * rect.width - rect.x;
        for (int x = left; x < right; ++x) {
            auto const source = from[x];
            auto const alpha = source >> 24;
            if (alpha == 255) {
                row[x] = source;
            } else if (alpha) {
                std::uint32_t result = 0;
                for (int shift = 0; shift < 32; shift += 8)
                    result |= std::min(255u, (source >> shift & 255) + ((row[x] >> shift & 255) * (255u - alpha) + 127) / 255) << shift;
                row[x] = result;
            }
        }
    }
}

}
