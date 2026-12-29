// SPDX-License-Identifier: BSD-2-Clause
#include "ButtonTip.h"

#include "Input.h"
#include "Output.h"
#include "PixelBuffer.h"
#include "Toplevel.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>

namespace Vitre {

// Measured in Windows Vista
static constexpr int s_delay = 500; // milliseconds
static constexpr int s_time = 5000; // until it goes away again
static constexpr int s_below = 18;  // the pointer
static constexpr int s_paddingX = 3;
static constexpr int s_paddingY = 2;

ButtonTip::ButtonTip(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              auto* tip = static_cast<ButtonTip*>(data);
              if (tip->m_buffer)
                  tip->Hide();
              else
                  tip->Show();
              return 0;
          },
          this))
{
}

ButtonTip::~ButtonTip()
{
    Hide();
    wl_event_source_remove(m_timer);
}

void ButtonTip::Hover(Toplevel const* window, int button)
{
    if (button < 0)
        window = nullptr;
    if (window == m_window && button == m_button)
        return;
    Hide();
    m_window = window;
    m_button = button;
    if (window && XdgPaths::IsSince("Vista"))
        wl_event_source_timer_update(m_timer, s_delay);
}

void ButtonTip::Hide()
{
    wl_event_source_timer_update(m_timer, 0);
    if (m_buffer)
        wlr_scene_node_destroy(&m_buffer->node);
    m_buffer = nullptr;
}

void ButtonTip::Show()
{
    using Button = Frame::Button;
    auto const button = Button(m_button);
    std::string const text = button == Button::Close          ? Translated("Close")
        : button == Button::Minimize                          ? Translated("Minimize")
        : m_window->GetPlacement() == Toplevel::Placement::Maximized ? Translated("Restore Down")
                                                              : Translated("Maximize");
    auto const& font = m_server.MenuText();
    int const width = font.Measure(text) + 2 * s_paddingX;
    int const height = font.Height() + 2 * s_paddingY;
    m_buffer = wlr_scene_buffer_create(m_server.LayerTree(Layer::Menu), nullptr);
    m_buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    SetPixels(m_buffer, width, height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, width, height, width);
        canvas.FillRect({ 0, 0, width, height }, Color::FromRgb(0x646464));
        canvas.FillRect({ 1, 1, width - 2, height - 2 }, Color::FromRgb(0xffffe1));
        font.Draw(pixels, width, height, { s_paddingX, s_paddingY, width - 2 * s_paddingX, height - 2 * s_paddingY }, text, Color::FromRgb(0), true);
    });
    auto const& input = m_server.GetInput();
    int x = int(input.X());
    int y = int(input.Y()) + s_below;
    if (auto const* output = m_server.OutputUnderCursor()) {
        auto const area = output->Area();
        x = std::max(area.x, std::min(x, area.x + area.width - width));
        y = std::max(area.y, std::min(y, area.y + area.height - height));
    }
    wlr_scene_node_set_position(&m_buffer->node, x, y);
    wl_event_source_timer_update(m_timer, s_time);
}

}
