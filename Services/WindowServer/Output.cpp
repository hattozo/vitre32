// SPDX-License-Identifier: BSD-2-Clause
#include "Output.h"

#include "LayerSurface.h"
#include "Monitors.h"
#include "SessionLock.h"
#include "Toplevel.h"
#include "Wireframe.h"

namespace Vitre32 {

Output::Output(Server& server, wlr_output* output)
    : m_server(server)
    , m_output(output)
{
    output->data = this;
    wlr_output_init_render(output, server.Allocator(), server.Renderer());

    server.GetMonitors().Enable(output);

    m_frame.Connect(output->events.frame, [this](void*) {
        wlr_scene_output_commit(m_sceneOutput, nullptr);
        timespec now {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        wlr_scene_output_send_frame_done(m_sceneOutput, &now);
    });
    m_commit.Connect(output->events.commit, [this](void* data) {
        auto const* state = static_cast<wlr_output_event_commit*>(data)->state;
        if (!(state->committed & WLR_OUTPUT_STATE_BUFFER))
            return;
        m_server.Lock().OutputShowedImage(m_output);
        if (!m_readImage)
            return;
        m_readImage = false;
        ScreenImage image;
        image.area = Area();
        image.scale = double(m_output->scale);
        // The coordinates would need translating on a rotated screen.
        auto* texture = m_output->transform == WL_OUTPUT_TRANSFORM_NORMAL ? wlr_texture_from_buffer(m_server.Renderer(), state->buffer) : nullptr;
        if (texture) {
            image.width = int(texture->width);
            image.height = int(texture->height);
            image.pixels.resize(std::size_t(image.width) * std::size_t(image.height));
            wlr_texture_read_pixels_options const options {
                .data = image.pixels.data(),
                .format = DRM_FORMAT_XRGB8888,
                .stride = std::uint32_t(image.width) * 4,
                .dst_x = 0,
                .dst_y = 0,
                .src_box = {},
            };
            if (!wlr_texture_read_pixels(texture, &options))
                image.pixels.clear();
            wlr_texture_destroy(texture);
        }
        m_server.ScreenImageRead(std::move(image));
    });
    m_requestState.Connect(output->events.request_state, [this](void* data) {
        // A nested window was resized, for example.
        wlr_output_commit_state(m_output, static_cast<wlr_output_event_request_state*>(data)->state);
        m_server.GetMonitors().Arrange();
        m_server.OutputsChanged();
    });
    m_destroy.Connect(output->events.destroy, [this](void*) { m_server.RemoveOutput(this); });

    float const black[4] = { 0, 0, 0, 1 };
    m_background = wlr_scene_rect_create(server.LayerTree(Layer::Background), 1, 1, black);
    wlr_scene_node_lower_to_bottom(&m_background->node);

    m_sceneOutput = wlr_scene_output_create(server.Scene(), output);
    auto* place = wlr_output_layout_add_auto(server.OutputLayout(), output);
    wlr_scene_output_layout_add_output(server.SceneLayout(), place, m_sceneOutput);
}

Output::~Output()
{
    m_output->data = nullptr;
    wlr_scene_node_destroy(&m_background->node);
}

void Output::MoveTo(int x, int y)
{
    auto const area = Area();
    if (area.x != x || area.y != y)
        wlr_output_layout_add(m_server.OutputLayout(), m_output, x, y);
}

void Output::ReadNextImage()
{
    m_readImage = true;
    wlr_output_schedule_frame(m_output);
}

wlr_box Output::Area() const
{
    wlr_box box {};
    wlr_output_layout_get_box(m_server.OutputLayout(), m_output, &box);
    return box;
}

void Output::Arrange()
{
    auto const area = Area();
    auto const desktop = m_server.CurrentTheme()[ColorRole::DesktopBackground];
    float const color[4] = { desktop.r / 255.0f, desktop.g / 255.0f, desktop.b / 255.0f, 1 };
    wlr_scene_rect_set_color(m_background, color);
    wlr_scene_rect_set_size(m_background, area.width, area.height);
    wlr_scene_node_set_position(&m_background->node, area.x, area.y);

    auto usable = area;
    // Panels reserve their space first, and the others get what is left.
    for (bool exclusive : { true, false }) {
        for (int layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; layer >= ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND; --layer) {
            for (auto const& surface : m_server.LayerSurfaces()) {
                auto const* handle = surface->Handle();
                if (handle->output == m_output && handle->initialized && int(handle->current.layer) == layer
                    && (handle->current.exclusive_zone > 0) == exclusive)
                    surface->Configure(area, usable);
            }
        }
    }
    m_usable = usable;
    for (auto const& toplevel : m_server.Toplevels())
        toplevel->OutputArranged();
}

}
