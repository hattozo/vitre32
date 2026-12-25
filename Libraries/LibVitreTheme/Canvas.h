// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Color.h"

#include <cstddef>

namespace Vitre {

struct Rect {
    int x { 0 };
    int y { 0 };
    int width { 0 };
    int height { 0 };

    constexpr int Right() const { return x + width; }   // exclusive
    constexpr int Bottom() const { return y + height; } // exclusive
    constexpr bool IsEmpty() const { return width <= 0 || height <= 0; }
    constexpr Rect Shrunken(int by) const { return { x + by, y + by, width - 2 * by, height - 2 * by }; }
    constexpr Rect Translated(int dx, int dy) const { return { x + dx, y + dy, width, height }; }

    bool operator==(Rect const&) const = default;
};

// What BevelPainter draws on. The compositor implements it on raw pixels and
// the Qt style on QPainter, so both produce identical geometry.
class Canvas {
public:
    virtual ~Canvas() = default;

    // Blends translucent colors over what is there.
    virtual void FillRect(Rect const&, Color) = 0;

    // Blends premultiplied ARGB32 pixels, one row after another.
    virtual void DrawPixels(Rect const&, std::uint32_t const*) = 0;

    // Alternating single pixels of a and b.
    virtual void FillDither(Rect const&, Color a, Color b);
    virtual void FillHorizontalGradient(Rect const&, Color from, Color to);
};

// Draws on premultiplied ARGB32 pixels, the format of wl_shm and wlr_buffer.
class PixelCanvas final : public Canvas {
public:
    // `stride` counts pixels, not bytes.
    PixelCanvas(std::uint32_t* pixels, int width, int height, std::ptrdiff_t stride)
        : m_pixels(pixels)
        , m_width(width)
        , m_height(height)
        , m_stride(stride)
    {
    }

    void FillRect(Rect const&, Color) override;
    void DrawPixels(Rect const&, std::uint32_t const*) override;

private:
    std::uint32_t* m_pixels;
    int m_width;
    int m_height;
    std::ptrdiff_t m_stride;
};

}
