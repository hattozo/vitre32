// SPDX-License-Identifier: BSD-2-Clause
#include "SceneRenderer.h"

#include "Backdrop.h"
#include "PixelBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace Vitre {

namespace {

class Region {
public:
    Region() { pixman_region32_init(&m_region); }
    explicit Region(wlr_box const& box) { pixman_region32_init_rect(&m_region, box.x, box.y, unsigned(std::max(0, box.width)), unsigned(std::max(0, box.height))); }
    ~Region() { pixman_region32_fini(&m_region); }
    Region(Region&& other) noexcept
        : Region()
    {
        std::swap(m_region, other.m_region);
    }
    Region& operator=(Region&& other) noexcept
    {
        std::swap(m_region, other.m_region);
        return *this;
    }

    pixman_region32_t* operator&() { return &m_region; }
    pixman_region32_t const* operator&() const { return &m_region; }
    bool IsEmpty() const { return !pixman_region32_not_empty(&m_region); }
    void Add(pixman_region32_t const* other) { pixman_region32_union(&m_region, &m_region, other); }
    void Subtract(pixman_region32_t const* other) { pixman_region32_subtract(&m_region, &m_region, other); }
    void Intersect(pixman_region32_t const* other) { pixman_region32_intersect(&m_region, &m_region, other); }

private:
    pixman_region32_t m_region;
};

wlr_box Grown(wlr_box const& box, int by) { return { box.x - by, box.y - by, box.width + 2 * by, box.height + 2 * by }; }

// The glass itself, and with `reach` all that shines into it
Region Around(Glass const& glass, int reach)
{
    Region region(Grown(glass.area, reach));
    if (auto const hole = Grown(glass.hole, -reach); hole.width > 0 && hole.height > 0)
        region.Subtract(&Region(hole));
    return region;
}

}

// The screen that is drawn, and how its buffer lies
struct SceneRenderer::Target {
    wlr_output* output;
    int x; // in the layout
    int y;
    int width; // of the buffer before it is turned
    int height;

    explicit Target(wlr_scene_output& scene)
        : output(scene.output)
        , x(scene.x)
        , y(scene.y)
    {
        wlr_output_transformed_resolution(output, &width, &height);
    }

    // As wlroots does it, so that neighbors have no gap between them.
    wlr_box ToBuffer(wlr_box const& box) const
    {
        auto const scale = double(output->scale);
        auto const place = [scale](int offset) { return int(std::round(offset * scale)); };
        wlr_box result { place(box.x), place(box.y), place(box.x + box.width) - place(box.x), place(box.y + box.height) - place(box.y) };
        wlr_box_transform(&result, &result, wlr_output_transform_invert(output->transform), width, height);
        return result;
    }
};

struct SceneRenderer::Item {
    wlr_scene_rect* rect { nullptr };
    wlr_scene_buffer* buffer { nullptr };
    wlr_texture* texture { nullptr };
    Glass const* glass { nullptr }; // in pixels of the buffer it is `inBuffer`
    Glass inBuffer {};
    wlr_box box {};  // in pixels of the buffer
    Region visible;  // what nothing else covers
    bool isOpaque { false };
};

SceneRenderer::SceneRenderer(wlr_renderer* renderer, wlr_allocator* allocator)
    : m_renderer(renderer)
    , m_allocator(allocator)
    , m_backdrop(Backdrop::Create(renderer))
{
    auto const* test = std::getenv("VITRE_TEST_SCENE_RENDERER");
    m_isForced = test && *test;
    m_checks = test && std::string_view(test) == "check";
}

SceneRenderer::~SceneRenderer()
{
    if (m_checkChain)
        wlr_swapchain_destroy(m_checkChain);
}

void SceneRenderer::SetStripes(int width, int height, std::vector<std::uint32_t> const& pixels)
{
    if (m_backdrop)
        m_backdrop->SetStripes(width, height, pixels);
}

bool SceneRenderer::HasGlass(wlr_scene_output& scene) const
{
    int width = 0;
    int height = 0;
    wlr_output_effective_resolution(scene.output, &width, &height);
    wlr_box const screen { scene.x, scene.y, width, height };
    return std::any_of(m_glasses.begin(), m_glasses.end(), [&](auto const& entry) {
        int x = 0;
        int y = 0;
        if (!wlr_scene_node_coords(entry.first, &x, &y))
            return false;
        auto area = entry.second.area;
        area.x += x;
        area.y += y;
        wlr_box common;
        return wlr_box_intersection(&common, &area, &screen);
    });
}

bool SceneRenderer::Commit(wlr_scene_output* scene)
{
    if (!m_isForced && !(m_backdrop && HasGlass(*scene)))
        return wlr_scene_output_commit(scene, nullptr);
    if (!wlr_scene_output_needs_frame(scene))
        return true;
    if (Show(*scene))
        return true;
    // All of it next time, whatever is wrong now
    wlr_damage_ring_add_whole(&scene->damage_ring);
    return false;
}

wlr_texture* SceneRenderer::TextureOf(wlr_scene_buffer& buffer)
{
    // The scene keeps the pictures that we made, and forgets them when there is
    // another. It drops their buffer once they are on the graphics card.
    auto& cached = buffer.WLR_PRIVATE.texture;
    if (cached || !buffer.buffer)
        return cached;
    if (auto const* client = wlr_client_buffer_get(buffer.buffer))
        return client->texture;
    cached = wlr_texture_from_buffer(m_renderer, buffer.buffer);
    return cached;
}

void SceneRenderer::Collect(std::vector<Item>& items, wlr_scene_node& node, int x, int y, Target const& target)
{
    if (!node.enabled)
        return;
    x += node.x;
    y += node.y;
    if (node.type == WLR_SCENE_NODE_TREE) {
        wlr_scene_node* child = nullptr;
        wl_list_for_each(child, &wlr_scene_tree_from_node(&node)->children, link) Collect(items, *child, x, y, target);
        return;
    }
    Item item;
    wlr_box box { x, y, 0, 0 };
    if (node.type == WLR_SCENE_NODE_RECT) {
        item.rect = wlr_scene_rect_from_node(&node);
        box.width = item.rect->width;
        box.height = item.rect->height;
        item.isOpaque = item.rect->color[3] == 1;
        if (item.rect->color[3] == 0)
            return;
    } else if (auto const it = m_glasses.find(&node); it != m_glasses.end()) {
        if (!m_backdrop)
            return;
        item.glass = &it->second;
        item.inBuffer = it->second;
        auto const move = [&](wlr_box part) {
            if (wlr_box_empty(&part))
                return wlr_box {};
            part.x += x;
            part.y += y;
            return target.ToBuffer(part);
        };
        item.inBuffer.area = move(it->second.area);
        item.inBuffer.hole = move(it->second.hole);
        item.inBuffer.corner = int(std::lround(double(it->second.corner) * double(target.output->scale)));
        item.box = item.inBuffer.area;
        items.push_back(std::move(item));
        return;
    } else {
        item.buffer = wlr_scene_buffer_from_node(&node);
        item.texture = TextureOf(*item.buffer);
        if (!item.texture || item.buffer->opacity == 0)
            return;
        bool const isTurned = item.buffer->transform & WL_OUTPUT_TRANSFORM_90;
        box.width = item.buffer->dst_width ? item.buffer->dst_width : int(isTurned ? item.texture->height : item.texture->width);
        box.height = item.buffer->dst_height ? item.buffer->dst_height : int(isTurned ? item.texture->width : item.texture->height);
        // A client may also say so of a picture that could have holes.
        Region holes({ 0, 0, box.width, box.height });
        holes.Subtract(&item.buffer->opaque_region);
        item.isOpaque = item.buffer->opacity == 1 && (item.buffer->WLR_PRIVATE.buffer_is_opaque || holes.IsEmpty());
    }
    item.box = target.ToBuffer(box);
    items.push_back(std::move(item));
}

bool SceneRenderer::Draw(wlr_scene_output& scene, wlr_buffer& buffer, pixman_region32_t& damage, bool isFinal)
{
    Target const target(scene);
    wlr_box const whole { 0, 0, buffer.width, buffer.height };
    std::vector<Item> items;
    Collect(items, scene.scene->tree.node, -target.x, -target.y, target);

    // From the front: what is covered needs no work. But glass shows what is
    // behind it, and something of what is behind the window that it belongs to.
    Region covered;
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        it->visible = it->glass ? Around(it->inBuffer, 0) : Region(it->box);
        it->visible.Intersect(&Region(whole));
        it->visible.Subtract(&covered);
        if (it->visible.IsEmpty())
            continue;
        if (it->glass)
            covered.Subtract(&Around(it->inBuffer, Backdrop::Reach));
        else if (it->isOpaque)
            covered.Add(&Region(it->box));
    }
    std::erase_if(items, [](Item const& item) { return item.visible.IsEmpty(); });

    // Glass needs all that shines into it anew, and not as it was with the glass
    // and the window above it. That in turn may be within other glass.
    for (bool isLarger = true; std::exchange(isLarger, false);) {
        for (auto const& item : items) {
            if (!item.glass)
                continue;
            auto needed = Around(item.inBuffer, Backdrop::Reach);
            needed.Intersect(&Region(whole));
            Region touched(whole);
            touched.Intersect(&needed);
            touched.Intersect(&damage);
            if (touched.IsEmpty())
                continue;
            needed.Subtract(&damage);
            if (needed.IsEmpty())
                continue;
            pixman_region32_union(&damage, &damage, &needed);
            isLarger = true;
        }
    }

    auto const isTouched = [&](Item const& item) {
        Region touched(whole);
        touched.Intersect(&item.visible);
        touched.Intersect(&damage);
        return !touched.IsEmpty();
    };
    std::erase_if(items, [&](Item const& item) { return !isTouched(item); });

    // There is only one pass, also for the glass: with NVIDIA, wlroots waits for
    // the graphics card at the end of each.
    auto& fences = scene.WLR_PRIVATE;
    bool const hasFences = isFinal && fences.in_timeline;
    wlr_buffer_pass_options start {};
    if (hasFences) {
        start.signal_timeline = fences.in_timeline;
        start.signal_point = ++fences.in_point;
    }
    auto* pass = wlr_renderer_begin_buffer_pass(m_renderer, &buffer, &start);
    if (!pass)
        return false;

    Region empty(whole);
    empty.Intersect(&damage);
    for (auto const& item : items) {
        if (item.isOpaque)
            empty.Subtract(&Region(item.box));
    }
    if (!empty.IsEmpty()) {
        wlr_render_rect_options options {};
        options.box = whole;
        options.color.a = 1;
        options.clip = &empty;
        options.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
        wlr_render_pass_add_rect(pass, &options);
    }

    for (auto& item : items) {
        if (item.glass) {
            m_backdrop->Draw(buffer, item.inBuffer);
            continue;
        }
        item.visible.Intersect(&damage);
        auto const blend = item.isOpaque ? WLR_RENDER_BLEND_MODE_NONE : WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
        if (item.rect) {
            auto const* color = item.rect->color;
            wlr_render_rect_options options {};
            options.box = item.box;
            options.color = { color[0], color[1], color[2], color[3] };
            options.clip = &item.visible;
            options.blend_mode = blend;
            wlr_render_pass_add_rect(pass, &options);
            continue;
        }
        auto& shown = *item.buffer;
        wlr_color_primaries primaries {};
        if (shown.primaries != 0)
            wlr_color_primaries_from_named(&primaries, shown.primaries);
        wlr_render_texture_options options {};
        options.texture = item.texture;
        options.src_box = shown.src_box;
        options.dst_box = item.box;
        options.alpha = &shown.opacity;
        options.clip = &item.visible;
        options.transform = wlr_output_transform_compose(wlr_output_transform_invert(shown.transform), target.output->transform);
        options.filter_mode = shown.filter_mode;
        options.blend_mode = blend;
        options.transfer_function = shown.transfer_function;
        options.primaries = shown.primaries != 0 ? &primaries : nullptr;
        options.color_encoding = shown.color_encoding;
        options.color_range = shown.color_range;
        options.wait_timeline = shown.WLR_PRIVATE.wait_timeline;
        options.wait_point = shown.WLR_PRIVATE.wait_point;
        wlr_render_pass_add_texture(pass, &options);
    }
    if (isFinal) {
        // Programs want to know when their picture is on the screen.
        for (auto const& item : items) {
            if (!item.buffer)
                continue;
            wlr_scene_output_sample_event event {};
            event.output = &scene;
            event.release_timeline = hasFences ? fences.in_timeline : nullptr;
            event.release_point = fences.in_point;
            wl_signal_emit_mutable(&item.buffer->events.output_sample, &event);
        }
    }
    wlr_output_add_software_cursors_to_render_pass(target.output, pass, &damage);
    return wlr_render_pass_submit(pass);
}

bool SceneRenderer::Show(wlr_scene_output& scene)
{
    auto* output = scene.output;
    static bool s_told = false;
    if (!std::exchange(s_told, true))
        wlr_log(WLR_INFO, "Drawing the scene myself, %s fences", scene.WLR_PRIVATE.in_timeline ? "with" : "without");
    wlr_output_state state;
    wlr_output_state_init(&state);
    bool isGood = false;
    if (wlr_output_configure_primary_swapchain(output, &state, &output->swapchain)) {
        if (auto* buffer = wlr_swapchain_acquire(output->swapchain)) {
            Region damage;
            wlr_damage_ring_rotate_buffer(&scene.damage_ring, buffer, &damage);
            Region const before = [&] {
                Region copy;
                copy.Add(&damage);
                return copy;
            }();
            isGood = Draw(scene, *buffer, *&damage, true);
            if (isGood) {
                // What is new on the screen: this buffer may be some pictures old.
                damage.Subtract(&before);
                damage.Add(&scene.WLR_PRIVATE.pending_commit_damage);
                wlr_output_state_set_damage(&state, &damage);
                wlr_output_state_set_buffer(&state, buffer);
                if (auto& fences = scene.WLR_PRIVATE; fences.in_timeline) {
                    wlr_output_state_set_wait_timeline(&state, fences.in_timeline, fences.in_point);
                    if (fences.out_timeline)
                        wlr_output_state_set_signal_timeline(&state, fences.out_timeline, ++fences.out_point);
                }
                isGood = wlr_output_commit_state(output, &state);
                if (isGood && m_checks)
                    Check(scene, *buffer);
            }
            wlr_buffer_unlock(buffer);
        }
    }
    wlr_output_state_finish(&state);
    return isGood;
}

void SceneRenderer::Check(wlr_scene_output& scene, wlr_buffer& shown)
{
    auto const* chain = scene.output->swapchain;
    if (!m_checkChain || m_checkChain->width != shown.width || m_checkChain->height != shown.height) {
        if (m_checkChain)
            wlr_swapchain_destroy(m_checkChain);
        m_checkChain = wlr_swapchain_create(m_allocator, shown.width, shown.height, &chain->format);
    }
    auto* complete = m_checkChain ? wlr_swapchain_acquire(m_checkChain) : nullptr;
    if (!complete)
        return;
    Region damage({ 0, 0, shown.width, shown.height });
    std::array<std::vector<std::uint32_t>, 2> pixels;
    bool isGood = Draw(scene, *complete, *&damage, false);
    for (std::size_t i = 0; i < 2 && isGood; ++i) {
        pixels[i].resize(std::size_t(shown.width) * std::size_t(shown.height));
        auto* texture = wlr_texture_from_buffer(m_renderer, i ? complete : &shown);
        wlr_texture_read_pixels_options options {};
        options.data = pixels[i].data();
        options.format = DRM_FORMAT_XRGB8888;
        options.stride = std::uint32_t(shown.width) * 4;
        isGood = texture && wlr_texture_read_pixels(texture, &options);
        if (texture)
            wlr_texture_destroy(texture);
    }
    wlr_buffer_unlock(complete);
    if (!isGood) {
        static bool s_told = false;
        if (!std::exchange(s_told, true))
            wlr_log(WLR_ERROR, "scene check: not possible here");
        return;
    }
    // With 125 % and the like, some pixels lie right between two of the picture,
    // and it depends on the part that is drawn which one is taken.
    bool const isFractional = scene.output->scale != std::floor(scene.output->scale);
    // Graphics cards round as they like, which adds up where glass is above glass.
    int const allowed = isFractional ? 24 : 4;
    int wrong = 0;
    int first = -1;
    for (std::size_t i = 0; i < pixels[0].size(); ++i) {
        auto const a = pixels[0][i];
        auto const b = pixels[1][i];
        for (int shift : { 0, 8, 16 }) {
            if (std::abs(int(a >> shift & 0xff) - int(b >> shift & 0xff)) > allowed) {
                ++wrong;
                first = first < 0 ? int(i) : first;
                break;
            }
        }
    }
    if (wrong <= (isFractional ? 20 : 0)) {
        wlr_log(WLR_INFO, "scene check: good");
        return;
    }
    wlr_log(WLR_ERROR, "scene check: %d pixels are WRONG, the first at %d,%d: %06x and not %06x", wrong, first % shown.width, first / shown.width, pixels[0][std::size_t(first)] & 0xffffff, pixels[1][std::size_t(first)] & 0xffffff);
    std::abort(); // so that a test fails
}

// The place

GlassNode::GlassNode(SceneRenderer& renderer, wlr_scene_tree* parent)
    : m_renderer(renderer)
    , m_buffer(wlr_scene_buffer_create(parent, nullptr))
{
    // Something for the scene to follow, that shows nothing by itself
    SetPixels(m_buffer, 1, 1, [](std::uint32_t*) {});
    m_buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    m_destroy.Connect(m_buffer->node.events.destroy, [this](void*) {
        m_destroy.Disconnect();
        m_renderer.m_glasses.erase(&m_buffer->node);
        m_buffer = nullptr;
    });
}

GlassNode::~GlassNode()
{
    if (m_buffer)
        wlr_scene_node_destroy(&m_buffer->node); // calls the listener
}

void GlassNode::Update(Glass const& glass)
{
    if (!m_buffer)
        return;
    // Its coordinates are those of the parent, and the node lies at its corner.
    auto inNode = glass;
    wlr_scene_node_set_position(&m_buffer->node, glass.area.x, glass.area.y);
    inNode.area.x = inNode.area.y = 0;
    inNode.hole.x -= glass.area.x;
    inNode.hole.y -= glass.area.y;
    wlr_scene_buffer_set_dest_size(m_buffer, std::max(1, glass.area.width), std::max(1, glass.area.height));
    auto const [it, isNew] = m_renderer.m_glasses.try_emplace(&m_buffer->node, inNode);
    if (isNew || !(it->second == inNode)) {
        it->second = inNode;
        // The same place may look different now.
        SetPixels(m_buffer, 1, 1, [](std::uint32_t*) {});
    }
}

}
