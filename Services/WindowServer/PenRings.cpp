// SPDX-License-Identifier: BSD-2-Clause
#include "PenRings.h"

#include "PixelBuffer.h"
#include "Server.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Vitre {

static constexpr int s_size = 48;

static std::uint32_t Now()
{
    timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

PenRings::PenRings(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<PenRings*>(data)->Advance();
        return 0; }, this))
{
}

PenRings::~PenRings()
{
    wl_event_source_remove(m_timer);
}

void PenRings::Show(Kind kind, double x, double y, int milliseconds)
{
    auto* buffer = wlr_scene_buffer_create(m_server.LayerTree(Layer::DragIcon)->node.parent, nullptr);
    buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    wlr_scene_node_place_above(&buffer->node, &m_server.LayerTree(Layer::DragIcon)->node);
    wlr_scene_node_set_position(&buffer->node, int(x) - s_size / 2, int(y) - s_size / 2);
    m_rings.push_back({ kind, buffer, Now(), std::max(1, milliseconds) });
    Draw(m_rings.back(), 0);
    wl_event_source_timer_update(m_timer, 16);
}

void PenRings::EndHold()
{
    std::erase_if(m_rings, [](Ring const& ring) {
        if (ring.kind == Kind::Hold)
            wlr_scene_node_destroy(&ring.buffer->node);
        return ring.kind == Kind::Hold;
    });
}

void PenRings::Advance()
{
    auto const now = Now();
    std::erase_if(m_rings, [&](Ring const& ring) {
        double const progress = double(now - ring.started) / ring.length;
        if (progress >= 1 && ring.kind != Kind::Hold) {
            wlr_scene_node_destroy(&ring.buffer->node);
            return true;
        }
        Draw(ring, std::min(progress, 1.0));
        return false;
    });
    if (std::ranges::any_of(m_rings, [&](Ring const& ring) { return now - ring.started < std::uint32_t(ring.length) + 32; }))
        wl_event_source_timer_update(m_timer, 16);
}

namespace {

struct Tone {
    double red;
    double green;
    double blue;
};

constexpr Tone Mixed(Tone const& one, Tone const& other, double part)
{
    return { one.red + (other.red - one.red) * part, one.green + (other.green - one.green) * part, one.blue + (other.blue - one.blue) * part };
}

constexpr Tone s_edge { 0.60, 0.69, 0.76 };
constexpr Tone s_light { 0.95, 0.97, 0.98 };
constexpr Tone s_line { 0.72, 0.79, 0.83 };
constexpr Tone s_white { 1, 1, 1 };
constexpr Tone s_blue { 0.25, 0.62, 0.92 };

}

// After pictures of the original: one or two thin lines for taps, a tube of light metal
// for the button of the pen, and the same tube closing clockwise while it is held.
void PenRings::Draw(Ring const& ring, double progress)
{
    static constexpr double outer = 20;
    static constexpr double thickness = 6;
    static constexpr double one = 13;
    bool const isHold = ring.kind == Kind::Hold;
    // An ordinary tap is over before anything of it is seen.
    double const strength = isHold ? std::clamp((progress * ring.length - 160) / 160, 0.0, 1.0) : progress < 0.4 ? 1 : (1 - progress) / 0.6;
    double const end = progress * 2 * std::numbers::pi;
    SetPixels(ring.buffer, s_size, s_size, [&](std::uint32_t* pixels) {
        // `shadow` is for what lies below the tube, a little to the right and down
        auto const tube = [&](double dx, double dy, double& cover) -> Tone {
            double const middle = outer - thickness / 2;
            double const distance = std::hypot(dx, dy);
            double across = distance - middle; // from the middle of the tube
            double half = thickness / 2;
            cover = 1;
            if (isHold) {
                double angle = std::atan2(dx, -dy);
                angle = angle < 0 ? angle + 2 * std::numbers::pi : angle;
                // A drop leads the way, and the tail fades.
                double const toEnd = std::hypot(dx - middle * std::sin(end), dy + middle * std::cos(end));
                bool const isInTail = angle <= end && std::abs(across) < half;
                if (toEnd < half + 1.5 && !(isInTail && toEnd > half)) {
                    across = toEnd;
                    half += 1;
                } else if (angle > end) {
                    cover = 0;
                } else {
                    cover = std::min(1.0, (angle + 0.15) / 1.2);
                }
            }
            cover *= std::clamp(half + 0.5 - std::abs(across), 0.0, 1.0);
            double const part = std::clamp(std::abs(across) / half, 0.0, 1.0);
            return Mixed(s_light, s_edge, part * part * (dx + dy > 0 ? 1.0 : 0.75));
        };
        for (int y = 0; y < s_size; ++y) {
            for (int x = 0; x < s_size; ++x) {
                double const dx = x + 0.5 - s_size / 2.0;
                double const dy = y + 0.5 - s_size / 2.0;
                double const distance = std::hypot(dx, dy);
                double alpha = 0;
                Tone tone = s_line;
                switch (ring.kind) {
                case Kind::Tap:
                case Kind::DoubleTap: {
                    double from = std::abs(distance - one);
                    if (ring.kind == Kind::DoubleTap)
                        from = std::min(from, std::abs(distance - outer));
                    double const line = std::clamp(1.6 - from, 0.0, 1.0);
                    double const inside = distance < (ring.kind == Kind::Tap ? one : outer) ? 0.3 : 0;
                    alpha = line + inside * (1 - line);
                    if (alpha > 0)
                        tone = Mixed(s_white, s_line, line / alpha);
                    break;
                }
                case Kind::Button:
                case Kind::Hold: {
                    tone = tube(dx, dy, alpha);
                    double shadow = 0;
                    tube(dx - 1.5, dy - 2, shadow);
                    if (alpha < 1 && shadow > 0) {
                        double const below = shadow * 0.25 * (1 - alpha);
                        tone = Mixed({ 0, 0, 0 }, tone, alpha / (alpha + below));
                        alpha += below;
                    }
                    break;
                }
                case Kind::ButtonTap: {
                    double const from = std::abs(distance - 13);
                    double const line = std::clamp(3.0 - from, 0.0, 1.0);
                    double const glow = std::clamp(1 - (from - 2) / 6, 0.0, 1.0);
                    alpha = std::max(line, glow * 0.8);
                    tone = Mixed(s_blue, s_white, line);
                    break;
                }
                }
                alpha *= strength;
                auto const part = [&](double value) { return std::uint32_t(std::lround(std::clamp(value * alpha, 0.0, 1.0) * 255)); };
                pixels[y * s_size + x] = part(1) << 24 | part(tone.red) << 16 | part(tone.green) << 8 | part(tone.blue);
            }
        }
    });
}

}
