// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <LibVitreTheme/Canvas.h>

#include <array>

namespace Vitre {

// SerenityOS's shadow bitmaps, which consist of two rows of eight cells:
//
//   top left (2 cells), top, top right (2), left top, left, left bottom
//   bottom left (2), bottom, bottom right (2), right top, right, right bottom
class ShadowImages {
public:
    // Null if they can't be read.
    static std::unique_ptr<ShadowImages> Load();
    // Those of menus and tooltips in Windows XP, only to the right and below
    static std::unique_ptr<ShadowImages> OfXp();

    struct Image {
        int cell { 0 };
        std::vector<std::uint32_t> pixels; // premultiplied, 8 by 2 cells
        std::uint32_t At(int column, int row, int x, int y) const
        {
            return pixels[std::size_t((row * cell + y) * 8 * cell + column * cell + x)];
        }
    };
    Image const& For(bool strong) const { return strong ? m_dark : m_light; }

    // Reads one such bitmap from the resources.
    static bool Read(char const* name, Image&);

private:
    Image m_dark;
    Image m_light;
};

// The shadow around a rectangle, or a frame drawn the same way. Input passes
// through it.
class Shadow {
public:
    explicit Shadow(wlr_scene_tree* parent); // goes below everything else in it
    ~Shadow();
    Shadow(Shadow const&) = delete;
    Shadow& operator=(Shadow const&) = delete;

    void Update(ShadowImages::Image const&, Rect const& around);

private:
    wlr_scene_tree* m_tree;
    std::array<wlr_scene_buffer*, 4> m_strips {}; // top, bottom, left, right
    ShadowImages::Image const* m_image { nullptr };
    Rect m_rect;
};

}
