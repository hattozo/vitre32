// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <array>
#include <unordered_map>

namespace Vitre {

class Backdrop;

// Glass, as Windows Vista has it: what is behind it shines through, blurred
// and with a tint. In coordinates of its node.
struct Glass {
    wlr_box area {};
    wlr_box hole {}; // where the window itself is
    int corner { 0 }; // radius of the outer corners
    std::array<float, 4> tint {}; // red, green, blue, and how much of it
    // Reflections, from a picture for the whole screen: how strong they are, and
    // how much they move with the glass
    float stripes { 0 };
    float parallax { 0 };

    bool operator==(Glass const& other) const
    {
        return wlr_box_equal(&area, &other.area) && wlr_box_equal(&hole, &other.hole) && corner == other.corner && tint == other.tint && stripes == other.stripes && parallax == other.parallax;
    }
};

// Shows the scene of wlroots on a screen. As long as there is no glass to be
// seen, wlroots does so itself. Otherwise this goes through the scene, and
// wlroots only draws the single pictures, with its own care for formats, colors
// and fences; the glass comes between them.
//
// VITRE_TEST_SCENE_RENDERER=1 does it that way always, and "check" also compares
// each picture, of which only the changed parts are drawn, with a complete one.
class SceneRenderer {
public:
    explicit SceneRenderer(wlr_renderer*, wlr_allocator*);
    ~SceneRenderer();
    SceneRenderer(SceneRenderer const&) = delete;
    SceneRenderer& operator=(SceneRenderer const&) = delete;

    // Not without a graphics card
    bool CanDrawGlass() const { return m_backdrop != nullptr; }
    // The picture for Glass::stripes, premultiplied
    void SetStripes(int width, int height, std::vector<std::uint32_t> const&);
    // The output has to be damaged for that, like wlr_scene_output_commit().
    bool Commit(wlr_scene_output*);

private:
    friend class GlassNode;
    struct Item;
    struct Target;

    bool HasGlass(wlr_scene_output&) const;
    void Collect(std::vector<Item>&, wlr_scene_node&, int x, int y, Target const&);
    // Everything in `damage` anew, which gets larger if glass needs that.
    bool Draw(wlr_scene_output&, wlr_buffer&, pixman_region32_t& damage, bool isFinal);
    bool Show(wlr_scene_output&);
    void Check(wlr_scene_output&, wlr_buffer& shown);
    wlr_texture* TextureOf(wlr_scene_buffer&);

    wlr_renderer* m_renderer;
    wlr_allocator* m_allocator;
    std::unique_ptr<Backdrop> m_backdrop;
    std::unordered_map<wlr_scene_node*, Glass> m_glasses;
    wlr_swapchain* m_checkChain { nullptr };
    bool m_isForced { false };
    bool m_checks { false };
};

// A place in the scene that is made of glass. It goes away with its parent.
class GlassNode {
public:
    GlassNode(SceneRenderer&, wlr_scene_tree* parent);
    ~GlassNode();
    GlassNode(GlassNode const&) = delete;
    GlassNode& operator=(GlassNode const&) = delete;

    void Update(Glass const&);
    wlr_scene_node* Node() const { return m_buffer ? &m_buffer->node : nullptr; }

private:
    SceneRenderer& m_renderer;
    wlr_scene_buffer* m_buffer;
    WlListener m_destroy;
};

}
