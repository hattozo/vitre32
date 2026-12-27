// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Perspective.h"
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
    // On a picture of the window alone, where nothing is behind the glass yet.
    // Nothing gets blurred then, as in Windows Vista while a window moves. `screen`
    // is what the reflections are for, in the same coordinates.
    bool DrawPlain(wlr_buffer&, Glass const&, wlr_box const& screen);

    // A picture of our own, also in smaller sizes, as it may be shown far away
    struct Texture {
        unsigned id { 0 };
        int width { 0 };
        int height { 0 };
    };
    // From the upper left of the buffer
    bool Keep(wlr_buffer&, int width, int height, Texture&);
    void Free(Texture&);
    // Within these parts of the buffer only. `glass` is that of the picture, in its pixels,
    // which depends on how bright it is behind it.
    bool DrawPicture(wlr_buffer&, Texture const&, Quad const&, double opacity, pixman_region32_t const& where, Glass const& glass);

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
    void Shine(Glass const&, wlr_box const& screen, bool isPlain); // the last step of both
    static bool IsGood(char const* what);

    wlr_renderer* m_renderer;
    std::unique_ptr<Programs> m_programs;
    Surface m_copy; // as large as the glass and what shines in
    std::array<Surface, 2> m_half;
    unsigned m_stripes { 0 };
    bool m_hasMipmaps { false };
};

}
