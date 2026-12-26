// SPDX-License-Identifier: BSD-2-Clause
#include "PopupEffects.h"

#include "Output.h"
#include "Server.h"
#include "WindowMotion.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <utility>

namespace Vitre {

static constexpr double s_duration = 165; // milliseconds, as in Windows
static constexpr double s_itemDuration = 350;
static constexpr int s_interval = 8;

static double Now()
{
    timespec now {};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    return double(now.tv_sec) * 1000 + double(now.tv_nsec) / 1e6;
}

static void SetOpacity(wlr_scene_node* node, float opacity)
{
    wlr_scene_node_for_each_buffer(node, [](wlr_scene_buffer* buffer, int, int, void* data) { wlr_scene_buffer_set_opacity(buffer, *static_cast<float*>(data)); }, &opacity);
}

class PopupEffects::Appearing {
public:
    Appearing(Style style, wlr_scene_node* node, wlr_scene_node* content, wlr_box const& size, Direction direction)
        : m_style(style)
        , m_node(node)
        , m_content(content)
        , m_size(size)
        , m_direction(direction)
        , m_x(content->x)
        , m_y(content->y)
    {
        m_destroy.Connect(node->events.destroy, [this](void*) {
            m_node = nullptr;
            m_destroy.Disconnect();
        });
        Apply();
    }

    wlr_scene_node* Node() const { return m_node; }

    // Returns whether it is complete, which must be what was drawn.
    bool Apply() const
    {
        if (!m_node)
            return true;
        double const progress = std::min((Now() - m_start) / s_duration, 1.0);
        if (m_style == Style::Fade) {
            SetOpacity(m_node, float(progress));
            return progress >= 1;
        }
        int const width = m_direction.x ? std::max(1, int(m_size.width * progress)) : m_size.width;
        int const height = m_direction.y ? std::max(1, int(m_size.height * progress)) : m_size.height;
        // The far end comes first, as if it slid out from behind something.
        int const hiddenX = m_direction.x > 0 ? m_size.width - width : 0;
        int const hiddenY = m_direction.y > 0 ? m_size.height - height : 0;
        int const x = m_direction.x < 0 ? m_size.width - width : 0;
        int const y = m_direction.y < 0 ? m_size.height - height : 0;
        if (m_content->type == WLR_SCENE_NODE_BUFFER) {
            auto* buffer = wlr_scene_buffer_from_node(m_content);
            wlr_fbox const source { double(hiddenX), double(hiddenY), double(width), double(height) };
            wlr_scene_buffer_set_source_box(buffer, progress < 1 ? &source : nullptr);
            wlr_scene_buffer_set_dest_size(buffer, progress < 1 ? width : 0, progress < 1 ? height : 0);
            wlr_scene_node_set_position(m_content, m_x + x, m_y + y);
        } else {
            wlr_box const clip { m_size.x + hiddenX, m_size.y + hiddenY, width, height };
            wlr_scene_subsurface_tree_set_clip(m_content, progress < 1 ? &clip : nullptr);
            wlr_scene_node_set_position(m_content, m_x + x - hiddenX, m_y + y - hiddenY);
        }
        return progress >= 1;
    }

private:
    Style m_style;
    wlr_scene_node* m_node;
    wlr_scene_node* m_content;
    wlr_box m_size;
    Direction m_direction;
    int m_x;
    int m_y;
    double m_start { Now() };
    WlListener m_destroy;
};

// Holds the images, as the program may be gone already.
class PopupEffects::Vanishing {
public:
    Vanishing(wlr_scene_tree* parent, wlr_scene_node* node, wlr_box const& item)
        : m_tree(wlr_scene_tree_create(parent))
        , m_item(item)
    {
        // The positions below count from the parent of the node.
        int x = 0;
        int y = 0;
        wlr_scene_node_coords(node, &x, &y);
        m_item.x += node->x;
        m_item.y += node->y;
        wlr_scene_node_set_position(&m_tree->node, x - node->x, y - node->y);
        wlr_scene_node_for_each_buffer(node, [](wlr_scene_buffer* buffer, int bufferX, int bufferY, void* data) { static_cast<Vanishing*>(data)->Copy(*buffer, bufferX, bufferY); }, this);
        Update();
    }
    ~Vanishing() { wlr_scene_node_destroy(&m_tree->node); }
    Vanishing(Vanishing const&) = delete;
    Vanishing& operator=(Vanishing const&) = delete;

    bool Update()
    {
        double const left = 1 - (Now() - m_start) / s_itemDuration;
        SetOpacity(&m_tree->node, float(std::max(left, 0.0)));
        return left > 0;
    }

private:
    // The part of it that belongs to the item.
    void Copy(wlr_scene_buffer& buffer, int x, int y)
    {
        if (!buffer.buffer)
            return;
        wlr_box const whole { x, y, buffer.dst_width ? buffer.dst_width : buffer.buffer->width, buffer.dst_height ? buffer.dst_height : buffer.buffer->height };
        wlr_box part {};
        if (!wlr_box_intersection(&part, &whole, &m_item))
            return;
        auto source = buffer.src_box;
        if (wlr_fbox_empty(&source))
            source = { 0, 0, double(buffer.buffer->width), double(buffer.buffer->height) };
        double const scaleX = source.width / whole.width;
        double const scaleY = source.height / whole.height;
        source = { source.x + (part.x - x) * scaleX, source.y + (part.y - y) * scaleY, part.width * scaleX, part.height * scaleY };
        auto* copy = wlr_scene_buffer_create(m_tree, buffer.buffer);
        wlr_scene_buffer_set_source_box(copy, &source);
        wlr_scene_buffer_set_dest_size(copy, part.width, part.height);
        copy->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
        wlr_scene_node_set_position(&copy->node, part.x, part.y);
    }

    wlr_scene_tree* m_tree;
    wlr_box m_item;
    double m_start { Now() };
};

// A picture of the popup takes its place, as nothing behind its glass is blurred
// while it moves.
class PopupEffects::Rising {
public:
    static constexpr double RiseTime = 170; // as filmed
    static constexpr double SinkTime = 150;
    static constexpr double Way = 16;
    static constexpr double WayDown = 24; // faster and faster

    Rising(Server& server, wlr_scene_tree* tree, wlr_box const& area, bool sinks)
        : m_server(server)
        , m_area(area)
        , m_sinks(sinks)
        , m_picture(std::make_shared<Picture>(server.GetSceneRenderer(), std::vector { tree }, area))
    {
        if (sinks) {
            auto const* output = server.OutputUnderCursor();
            if (!output || !m_picture->Freeze(output->Area(), output->Handle()->scale))
                return;
            int x = 0;
            int y = 0;
            wlr_scene_node_coords(&tree->node, &x, &y);
            m_area.x += x;
            m_area.y += y;
            m_node = std::make_unique<PictureNode>(server.GetSceneRenderer(), server.LayerTree(Layer::Menu), m_picture);
        } else {
            m_tree = tree;
            m_node = std::make_unique<PictureNode>(server.GetSceneRenderer(), tree, m_picture);
            server.GetSceneRenderer().SetHidden(&tree->node, true);
            m_destroy.Connect(tree->node.events.destroy, [this](void*) { Show(); });
        }
        Update();
    }
    ~Rising() { Show(); }
    Rising(Rising const&) = delete;
    Rising& operator=(Rising const&) = delete;

    wlr_scene_tree* Tree() const { return m_tree; }

    // Returns whether it goes on.
    bool Update()
    {
        if (!m_node || !m_node->Node() || (!m_sinks && !m_tree))
            return false;
        double const progress = (Now() - m_start) / (m_sinks ? SinkTime : RiseTime) / WindowMotions::Slowness();
        if (progress >= 1) {
            Show();
            return false;
        }
        double const rest = (1 - progress) * (1 - progress);
        double const shown = m_sinks ? 1 - std::pow(progress, 1.5) : 1 - rest;
        double const down = m_sinks ? WayDown * progress * progress : Way * rest;
        m_node->Update(Motion::Flat({ double(m_area.x), m_area.y + down, double(m_area.width), double(m_area.height) }), shown);
        return true;
    }

private:
    void Show()
    {
        auto* tree = std::exchange(m_tree, nullptr);
        if (!tree)
            return;
        m_server.GetSceneRenderer().SetHidden(&tree->node, false);
        m_destroy.Disconnect();
        m_server.DamageScreens();
    }

    Server& m_server;
    wlr_box m_area;
    bool m_sinks;
    std::shared_ptr<Picture> m_picture;
    std::unique_ptr<PictureNode> m_node;
    wlr_scene_tree* m_tree { nullptr };
    double m_start { Now() };
    WlListener m_destroy;
};

void PopupEffects::Rise(wlr_scene_tree* tree, wlr_box const& area)
{
    if (!m_server.AnimatesWindows() || !m_server.HasGlass() || !m_server.GetSceneRenderer().CanDrawPictures() || wlr_box_empty(&area))
        return;
    m_rising.push_back(std::make_unique<Rising>(m_server, tree, area, false));
    wl_event_source_timer_update(m_timer, s_interval);
}

void PopupEffects::Sink(wlr_scene_tree* tree, wlr_box const& area)
{
    std::erase_if(m_rising, [&](auto const& effect) { return effect->Tree() == tree; });
    if (!m_server.AnimatesWindows() || !m_server.HasGlass() || !m_server.GetSceneRenderer().CanDrawPictures() || wlr_box_empty(&area))
        return;
    m_rising.push_back(std::make_unique<Rising>(m_server, tree, area, true));
    wl_event_source_timer_update(m_timer, s_interval);
}

PopupEffects::PopupEffects(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<PopupEffects*>(data)->Update();
        return 0; }, this))
{
}

PopupEffects::~PopupEffects() { wl_event_source_remove(m_timer); }

void PopupEffects::Load(ConfigFile const& settings)
{
    auto const style = settings.Get("Appearance", "MenuEffect").value_or("");
    m_style = style == "None" ? Style::None : style == "Scroll" ? Style::Scroll : Style::Fade;
}

void PopupEffects::Appear(wlr_scene_node* node, wlr_scene_node* content, wlr_box const& size, Direction direction, bool alwaysScroll)
{
    if (m_style == Style::None || wlr_box_empty(&size))
        return;
    m_appearing.push_back(std::make_unique<Appearing>(alwaysScroll ? Style::Scroll : m_style, node, content, size, direction));
    wl_event_source_timer_update(m_timer, s_interval);
}

void PopupEffects::Refresh(wlr_scene_node* node)
{
    for (auto const& effect : m_appearing) {
        if (effect->Node() == node)
            effect->Apply();
    }
}

void PopupEffects::Vanish(wlr_scene_node* node, wlr_box const& item)
{
    std::erase_if(m_appearing, [&](auto const& effect) { return effect->Node() == node; });
    // In Windows 98, nothing stayed.
    if (m_style != Style::Fade || wlr_box_empty(&item))
        return;
    m_vanishing.push_back(std::make_unique<Vanishing>(m_server.LayerTree(Layer::Menu), node, item));
    wl_event_source_timer_update(m_timer, s_interval);
}

void PopupEffects::Update()
{
    std::erase_if(m_appearing, [](auto const& effect) { return effect->Apply(); });
    std::erase_if(m_vanishing, [](auto const& effect) { return !effect->Update(); });
    std::erase_if(m_rising, [](auto const& effect) { return !effect->Update(); });
    if (!m_appearing.empty() || !m_vanishing.empty() || !m_rising.empty())
        wl_event_source_timer_update(m_timer, s_interval);
}

}
