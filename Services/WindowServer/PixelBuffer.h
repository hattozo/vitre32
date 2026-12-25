// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <LibVitreTheme/Canvas.h>

namespace Vitre {

// Shows what `draw` paints in a scene buffer. `draw` gets width * height
// transparent, premultiplied ARGB32 pixels.
void SetPixels(wlr_scene_buffer*, int width, int height, std::function<void(std::uint32_t* pixels)> const& draw);

// The same as a buffer, which the caller has to drop.
wlr_buffer* CreatePixels(int width, int height, std::function<void(std::uint32_t* pixels)> const& draw);

// Goes up with each of them, to see that something is new
std::uint64_t PixelChanges();

// Draws on another canvas, moved by an offset.
class TranslatedCanvas final : public Canvas {
public:
    TranslatedCanvas(Canvas& target, int dx, int dy)
        : m_target(target)
        , m_dx(dx)
        , m_dy(dy)
    {
    }
    void FillRect(Rect const& rect, Color color) override { m_target.FillRect(rect.Translated(m_dx, m_dy), color); }
    void DrawPixels(Rect const& rect, std::uint32_t const* pixels) override { m_target.DrawPixels(rect.Translated(m_dx, m_dy), pixels); }

private:
    Canvas& m_target;
    int m_dx;
    int m_dy;
};

}
