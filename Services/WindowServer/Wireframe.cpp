// SPDX-License-Identifier: BSD-2-Clause
#include "Wireframe.h"

#include "PixelBuffer.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>

namespace Vitre {

static constexpr double s_duration = 200; // milliseconds

Wireframe::Wireframe(Server const& server, wlr_box const& from, wlr_box const& to, std::string title, WindowIcons::Pixels const* icon)
    : m_server(server)
    , m_from(from)
    , m_to(to)
    , m_title(std::move(title))
    , m_bar(wlr_scene_buffer_create(server.LayerTree(Layer::Overlay), nullptr))
{
    if (icon)
        m_icon = *icon;
    m_bar->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
}

Wireframe::~Wireframe() { wlr_scene_node_destroy(&m_bar->node); }

bool Wireframe::Update(double milliseconds)
{
    double const progress = std::min(milliseconds / s_duration, 1.0);
    auto const between = [&](int from, int to) { return from + int((to - from) * progress); };
    auto const& theme = m_server.CurrentTheme();
    int const height = theme[MetricRole::CaptionHeight] - 1; // as measured
    int const width = std::max(height, between(m_from.width, m_to.width));
    SetPixels(m_bar, width, height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, width, height, width);
        auto const colors = StylePainter::ColorsFor(WindowState::Active, theme);
        StylePainter::DrawFlyingTitleBar(canvas, { 0, 0, width, height }, std::max(m_from.width, m_to.width), theme);
        if (m_icon)
            BlendIcon(pixels, width, height, { 2, (height - WindowIcons::Size) / 2, WindowIcons::Size, WindowIcons::Size }, *m_icon);
        int const left = m_icon ? 20 : 2;
        m_server.TitleText().Draw(pixels, width, height, { left, 0, width - left - 2, height }, m_title, colors.text);
    });
    wlr_scene_node_set_position(&m_bar->node, between(m_from.x, m_to.x), between(m_from.y, m_to.y));
    return progress < 1;
}

}
