// SPDX-License-Identifier: BSD-2-Clause
#include "PopupEffects.h"

#include "Server.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace Vitre {

static constexpr double s_duration = 165; // milliseconds, as in Windows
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
    double Progress() const { return std::min((Now() - m_start) / s_duration, 1.0); }

    void Apply() const
    {
        if (!m_node)
            return;
        double const progress = Progress();
        if (m_style == Style::Fade) {
            SetOpacity(m_node, float(progress));
            return;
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
    Vanishing(wlr_scene_tree* parent, wlr_scene_node* node, double opacity)
        : m_tree(wlr_scene_tree_create(parent))
        , m_opacity(opacity)
    {
        wlr_scene_node_for_each_buffer(node, [](wlr_scene_buffer* buffer, int x, int y, void* data) {
            if (!buffer->buffer)
                return;
            auto* copy = wlr_scene_buffer_create(static_cast<wlr_scene_tree*>(data), buffer->buffer);
            wlr_scene_buffer_set_source_box(copy, &buffer->src_box);
            wlr_scene_buffer_set_dest_size(copy, buffer->dst_width, buffer->dst_height);
            wlr_scene_buffer_set_transform(copy, buffer->transform);
            copy->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
            wlr_scene_node_set_position(&copy->node, x, y); }, m_tree);
        Update();
    }
    ~Vanishing() { wlr_scene_node_destroy(&m_tree->node); }
    Vanishing(Vanishing const&) = delete;
    Vanishing& operator=(Vanishing const&) = delete;

    bool Update()
    {
        double const left = m_opacity - (Now() - m_start) / s_duration;
        SetOpacity(&m_tree->node, float(std::max(left, 0.0)));
        return left > 0;
    }

private:
    wlr_scene_tree* m_tree;
    double m_opacity;
    double m_start { Now() };
};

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

void PopupEffects::Vanish(wlr_scene_node* node)
{
    double opacity = 1;
    std::erase_if(m_appearing, [&](auto const& effect) {
        if (effect->Node() != node)
            return false;
        opacity = effect->Progress();
        return true;
    });
    // Those of Windows 98 were gone at once.
    if (m_style != Style::Fade)
        return;
    m_vanishing.push_back(std::make_unique<Vanishing>(m_server.LayerTree(Layer::Menu), node, opacity));
    wl_event_source_timer_update(m_timer, s_interval);
}

void PopupEffects::Update()
{
    std::erase_if(m_appearing, [](auto const& effect) {
        effect->Apply();
        return !effect->Node() || effect->Progress() >= 1;
    });
    std::erase_if(m_vanishing, [](auto const& effect) { return !effect->Update(); });
    if (!m_appearing.empty() || !m_vanishing.empty())
        wl_event_source_timer_update(m_timer, s_interval);
}

}
