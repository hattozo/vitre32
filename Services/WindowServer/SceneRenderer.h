// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Perspective.h"
#include "Wlr.h"

#include <LibVitreTheme/GlassFrame.h>

#include <array>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace Vitre {

class Backdrop;
class Picture;
class PictureNode;

// Glass, as Windows Vista has it: what is behind it shines through, blurred
// and with a tint. In coordinates of its node.
struct Glass {
    wlr_box area {};
    wlr_box hole {}; // where the window itself is
    int corner { 0 }; // radius of the outer corners
    bool isFlatBelow { false }; // only the upper ones are round
    bool isClear { false }; // nothing behind it is blurred
    std::array<float, 4> tint {}; // red, green, blue, and how much of it
    // More of the tint where it is light behind the glass, and how much of what is
    // behind it can be seen; less than 0 for the rest beside the tint
    float glow { 0 };
    float behind { -1 };
    void SetTint(GlassFrame::Tint const&);
    // Reflections, from a picture for the whole screen: how strong they are, and
    // how much they move with the glass
    float stripes { 0 };
    float parallax { 0 };

    bool operator==(Glass const& other) const
    {
        return wlr_box_equal(&area, &other.area) && wlr_box_equal(&hole, &other.hole) && corner == other.corner && isFlatBelow == other.isFlatBelow && isClear == other.isClear && tint == other.tint && glow == other.glow && behind == other.behind && stripes == other.stripes && parallax == other.parallax;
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
    // Whether windows can be shown in space, once there was a picture
    bool CanDrawPictures() const { return m_backdrop && !m_picturesFail; }
    // Such a part of the scene is not drawn where it is, as something else shows
    // it. Programs and the pointer don't notice. Its PictureNodes are drawn, except
    // those that are a part of it.
    // Enlarges the finished picture around a point, which stays where it is.
    void SetMagnification(double by) { m_magnification = by; }
    double Magnification() const { return m_magnification; }
    void SetCenter(double x, double y) { m_centerX = x, m_centerY = y; }

    void SetHidden(wlr_scene_node*, bool);
    // A part of the screen looks different, and the scene doesn't know. The graphics card
    // has to be told as well, or real screens keep what they show there.
    static void AddDamage(wlr_scene_output&, wlr_box const& inBuffer);
    // The picture for Glass::stripes, premultiplied
    void SetStripes(int width, int height, std::vector<std::uint32_t> const&);
    // The output has to be damaged for that, like wlr_scene_output_commit().
    bool Commit(wlr_scene_output*);

private:
    friend class GlassNode;
    friend class Picture;
    friend class PictureNode;
    struct Item;
    struct Target;

    bool HasGlass(wlr_scene_output&) const;
    enum class Which { Shown, OnlyPictures, NoPictures };
    void Collect(std::vector<Item>&, wlr_scene_node&, int x, int y, Target const&, Which = Which::Shown);
    void Paint(wlr_render_pass*, wlr_buffer&, Item const&, Target const&, pixman_region32_t const& where);
    // What a Picture shows, in a texture of its own
    bool Take(Picture&, wlr_box const& screen, float scale);
    // Everything in `damage` anew, which gets larger if glass needs that.
    bool Draw(wlr_scene_output&, wlr_buffer&, pixman_region32_t& damage, bool isFinal);
    bool Show(wlr_scene_output&);
    bool DrawEnlarged(wlr_scene_output&, wlr_buffer&);
    void Check(wlr_scene_output&, wlr_buffer& shown);
    wlr_texture* TextureOf(wlr_scene_buffer&);

    wlr_renderer* m_renderer;
    wlr_allocator* m_allocator;
    std::unique_ptr<Backdrop> m_backdrop;
    std::unordered_map<wlr_scene_node*, Glass> m_glasses;
    std::unordered_map<wlr_scene_node*, PictureNode const*> m_pictures;
    std::unordered_set<wlr_scene_node*> m_hidden;
    // Where pictures are drawn, before they are kept
    wlr_buffer* m_canvas { nullptr };
    std::uint32_t m_format { 0 };
    std::vector<std::uint64_t> m_modifiers;
    bool m_picturesFail { false };
    wlr_swapchain* m_checkChain { nullptr };
    wlr_swapchain* m_plainChain { nullptr }; // for what is then enlarged
    double m_magnification { 1 };
    double m_centerX { 0 };
    double m_centerY { 0 };
    bool m_isForced { false };
    bool m_checks { false };
};

// What a part of the scene looks like, such as a window with its frame, to show it
// somewhere else, smaller or in space. It follows all changes.
class Picture {
public:
    // `area` counts from the corner of the first one. All of them must have the
    // same parent, and are drawn above each other.
    Picture(SceneRenderer&, std::vector<wlr_scene_tree*> const& sources, wlr_box const& area);
    ~Picture();
    Picture(Picture const&) = delete;
    Picture& operator=(Picture const&) = delete;

    void SetArea(wlr_box const& area) { m_area = area; }
    wlr_box Area() const { return m_area; }
    // It stays as it is now, even if the source goes away. `isClosing`: programs
    // have just hidden their window. False if there is none.
    bool Freeze(wlr_box const& screen, float scale, bool isClosing = false);

private:
    friend class SceneRenderer;
    struct Source {
        wlr_scene_tree* tree;
        std::unique_ptr<WlListener> destroy;
    };
    struct Kept;
    SceneRenderer& m_renderer;
    std::vector<Source> m_sources;
    wlr_box m_area;
    std::unique_ptr<Kept> m_kept;
    bool m_isFrozen { false };
    bool m_isClosing { false };
};

// A place in the scene that shows a picture. It goes away with its parent, and
// takes no input.
class PictureNode {
public:
    PictureNode(SceneRenderer&, wlr_scene_tree* parent, std::shared_ptr<Picture>);
    ~PictureNode();
    PictureNode(PictureNode const&) = delete;
    PictureNode& operator=(PictureNode const&) = delete;

    // Where the corners of the picture are, in coordinates of the parent. Always
    // shows what is new, too.
    void Update(Quad const&, double opacity);
    wlr_scene_node* Node() const { return m_buffer ? &m_buffer->node : nullptr; }
    // It belongs to what it lies in, like the live picture of a window on a popup, and
    // is seen in pictures of that. Others only show something in another place.
    void SetIsPart() { m_isPart = true; }

private:
    friend class SceneRenderer;
    void Damage() const;
    SceneRenderer& m_renderer;
    std::shared_ptr<Picture> m_picture;
    wlr_scene_buffer* m_buffer;
    Quad m_quad {}; // from the corner of the node
    double m_opacity { 0 };
    bool m_isPart { false };
    WlListener m_destroy;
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
