// SPDX-License-Identifier: BSD-2-Clause
#include "Output.h"

#include "GlassSheet.h"
#include "Input.h"
#include "LayerSurface.h"
#include "Monitors.h"
#include "SceneRenderer.h"
#include "SessionLock.h"
#include "Toplevel.h"
#include "WindowMotion.h"

namespace Vitre {

Output::Output(Server& server, wlr_output* output)
    : m_server(server)
    , m_output(output)
{
    output->data = this;
    wlr_output_init_render(output, server.Allocator(), server.Renderer());

    server.GetMonitors().Enable(output);

    m_frame.Connect(output->events.frame, [this](void*) {
        auto const* before = m_image;
        if (!m_server.IsFrozen()) {
            m_server.Motions().Advance();
            m_server.GetPeek().Advance();
            m_server.Snap().Advance();
            m_server.AdvanceCycle();
            // The enlarged picture follows the pointer.
            m_server.GetSceneRenderer().SetCenter(m_server.GetInput().CursorX(), m_server.GetInput().CursorY());
            m_server.GetSceneRenderer().Commit(m_sceneOutput);
        }
        if (m_image != before)
            m_server.GetInput().ScreenChanged();
        timespec now {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        wlr_scene_output_send_frame_done(m_sceneOutput, &now);
    });
    m_commit.Connect(output->events.commit, [this](void* data) {
        auto const* state = static_cast<wlr_output_event_commit*>(data)->state;
        if (!(state->committed & WLR_OUTPUT_STATE_BUFFER))
            return;
        if (state->buffer)
            wlr_buffer_lock(state->buffer);
        if (m_image)
            wlr_buffer_unlock(m_image);
        m_image = state->buffer;
        m_server.Lock().OutputShowedImage(m_output);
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
    if (m_image)
        wlr_buffer_unlock(m_image);
    wlr_scene_node_destroy(&m_background->node);
}

void Output::MoveTo(int x, int y)
{
    auto const area = Area();
    if (area.x != x || area.y != y)
        wlr_output_layout_add(m_server.OutputLayout(), m_output, x, y);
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
    auto const desktop = m_server.CurrentTheme()[ColorRole::Background];
    float const color[4] = { desktop.r / 255.0f, desktop.g / 255.0f, desktop.b / 255.0f, 1 };
    wlr_scene_rect_set_color(m_background, color);
    wlr_scene_rect_set_size(m_background, area.width, area.height);
    wlr_scene_node_set_position(&m_background->node, area.x, area.y);

    auto usable = area;
    // Panels reserve their space first, and the others get what is left.
    for (bool exclusive : { true, false }) {
        if (exclusive && m_server.IsEnding())
            continue; // the panels are gone
        for (int layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; layer >= ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND; --layer) {
            for (auto const& surface : m_server.LayerSurfaces()) {
                auto const* handle = surface->Handle();
                if (handle->output == m_output && handle->initialized && int(handle->current.layer) == layer
                    && (handle->current.exclusive_zone > 0) == exclusive)
                    surface->Configure(area, usable);
            }
        }
    }
    bool const changed = !wlr_box_equal(&m_usable, &usable);
    m_usable = usable;
    if (changed)
        m_server.UsableAreaChanged();
    for (auto const& toplevel : m_server.Toplevels())
        toplevel->OutputArranged();
}

}
