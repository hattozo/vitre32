// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SceneRenderer.h"

namespace Vitre {

// Draws glass with shaders of our own, in the middle of a pass of wlroots. It
// shares the OpenGL context of that, which draws at once and not at the end of
// the pass, and puts back what wlroots has set there.
class Backdrop {
public:
    // How far away something still shines into the blurred picture
    static constexpr int Reach = 10;

    // Null if wlroots doesn't use OpenGL, or if the driver refuses.
    static std::unique_ptr<Backdrop> Create(wlr_renderer*);
    ~Backdrop();

    void SetStripes(int width, int height, std::vector<std::uint32_t> const&);
    // In pixels of the buffer. Whatever is behind must be there already, also
    // around the glass, as far as Reach.
    bool Draw(wlr_buffer&, Glass const&);

private:
    struct Programs;
    struct Surface {
        unsigned texture { 0 };
        unsigned framebuffer { 0 };
        int width { 0 };
        int height { 0 };
        unsigned format { 0 };
    };
    explicit Backdrop(wlr_renderer*);
    static void Resize(Surface&, int width, int height, unsigned format);

    wlr_renderer* m_renderer;
    std::unique_ptr<Programs> m_programs;
    Surface m_copy; // as large as the glass and what shines in
    std::array<Surface, 2> m_half;
    unsigned m_stripes { 0 };
};

}
