// SPDX-License-Identifier: BSD-2-Clause
#include "GlassSheet.h"

#include "PixelBuffer.h"
#include "Output.h"
#include "Server.h"
#include "Toplevel.h"
#include "WindowMotion.h"

#include <LibVitreTheme/GlassFrame.h>

#include <algorithm>
#include <cmath>

namespace Vitre {

using Clock = std::chrono::steady_clock;

static constexpr double s_peekTime = 250; // milliseconds, as filmed
static constexpr double s_snapTime = 200;
static constexpr double s_rippleTime = 450; // from memory, as it was not to be filmed
static constexpr int s_refresh = 33;
static constexpr int s_corner = 16; // of the outline that isn't stretched
static constexpr int s_margin = 7;  // of the sheet that shows where a window goes

static double Since(Clock::time_point& last)
{
    auto const now = Clock::now();
    auto const before = std::exchange(last, now);
    return std::chrono::duration<double, std::milli>(now - before).count() / WindowMotions::Slowness();
}

GlassSheet::GlassSheet(Server& server, wlr_scene_tree* parent)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(parent))
{
    m_destroy.Connect(m_tree->node.events.destroy, [this](void*) {
        m_destroy.Disconnect();
        m_tree = nullptr;
    });
    m_glass = std::make_unique<GlassNode>(server.GetSceneRenderer(), m_tree);
    using namespace GlassFrame;
    // A small one is cut into its corners and into one row of each side, which is
    // stretched to the size of any other.
    int const size = 2 * s_corner + 1;
    int const width = ShadowLeft + size + ShadowRight;
    int const height = ShadowTop + size + ShadowBottom;
    std::vector<std::uint32_t> all(std::size_t(width) * std::size_t(height));
    // Large enough for the shadow, whose corners are larger
    int const whole = 200;
    std::vector<std::uint32_t> pixels(std::size_t(whole) * std::size_t(whole));
    PixelCanvas canvas(pixels.data(), whole, whole, whole);
    Rect const frame { ShadowLeft, ShadowTop, whole - ShadowLeft - ShadowRight, whole - ShadowTop - ShadowBottom };
    DrawShadow(canvas, frame, server.CurrentTheme(), WindowState::Inactive);
    DrawOutline(canvas, frame, server.CurrentTheme());
    auto const from = [&](int at, int before, int length) { return at < before + s_corner ? at : at == before + s_corner ? whole / 2 : whole - (length - at); };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            all[std::size_t(y * width + x)] = pixels[std::size_t(from(y, ShadowTop, height) * whole + from(x, ShadowLeft, width))];
    }
    int const columns[] = { 0, ShadowLeft + s_corner, ShadowLeft + s_corner + 1, width };
    int const rows[] = { 0, ShadowTop + s_corner, ShadowTop + s_corner + 1, height };
    std::size_t next = 0;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            if (row == 1 && column == 1)
                continue;
            auto*& edge = m_edges[next++];
            edge = wlr_scene_buffer_create(m_tree, nullptr);
            edge->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
            int const w = columns[column + 1] - columns[column];
            int const h = rows[row + 1] - rows[row];
            SetPixels(edge, w, h, [&](std::uint32_t* target) {
                for (int y = 0; y < h; ++y)
                    std::copy_n(all.data() + (rows[row] + y) * width + columns[column], w, target + y * w);
            });
        }
    }
}

GlassSheet::~GlassSheet()
{
    m_glass.reset();
    if (m_tree)
        wlr_scene_node_destroy(&m_tree->node); // calls the listener
}

void GlassSheet::Update(wlr_box const& frame, double opacity)
{
    if (!m_tree)
        return;
    using namespace GlassFrame;
    bool const isShown = opacity > 0 && frame.width > 2 * s_corner && frame.height > 2 * s_corner;
    wlr_scene_node_set_enabled(&m_tree->node, isShown);
    if (!isShown)
        return;
    wlr_scene_node_set_position(&m_tree->node, frame.x, frame.y);
    int const x[] = { -ShadowLeft, s_corner, frame.width - s_corner, frame.width + ShadowRight };
    int const y[] = { -ShadowTop, s_corner, frame.height - s_corner, frame.height + ShadowBottom };
    std::size_t next = 0;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            if (row == 1 && column == 1)
                continue;
            auto* edge = m_edges[next++];
            wlr_scene_node_set_position(&edge->node, x[column], y[row]);
            wlr_scene_buffer_set_dest_size(edge, x[column + 1] - x[column], y[row + 1] - y[row]);
            wlr_scene_buffer_set_opacity(edge, float(opacity));
        }
    }
    auto const& theme = m_server.CurrentTheme();
    auto const tint = TintOf(theme, WindowState::Active, false);
    Glass glass;
    glass.area = { 0, 0, frame.width, frame.height };
    glass.corner = CornerRadius;
    glass.isClear = true;
    glass.tint = { 1, 1, 1, float(0.04 * opacity) };
    glass.stripes = float(tint.stripes * opacity);
    glass.parallax = float(Parallax);
    m_glass->Update(glass);
}

// Peek

struct Peek::Covered {
    Toplevel* window;
    wlr_scene_node* hidden;
    std::shared_ptr<Picture> picture;
    std::unique_ptr<PictureNode> node;
    std::unique_ptr<GlassSheet> sheet;
    double level { 0 }; // 1 for only glass
    double goal { 1 };
};

struct Peek::Front {
    Toplevel* window;
    std::shared_ptr<Picture> picture;
    std::unique_ptr<PictureNode> node;
    double level { 0 };
    double goal { 1 };
};

Peek::Peek(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              static_cast<Peek*>(data)->Advance();
              return 0;
          },
          this))
{
}

Peek::~Peek()
{
    Clear();
    wl_event_source_remove(m_timer);
}

static Quad PlaceOf(Toplevel const& window)
{
    auto const area = window.PictureArea();
    return Motion::Flat({ double(area.x + window.X()), double(area.y + window.Y()), double(area.width), double(area.height) });
}

void Peek::Show(Toplevel* only)
{
    if (!m_server.HasGlass() || !m_server.GetSceneRenderer().CanDrawPictures() || m_server.IsCycling() || m_server.IsEnding())
        return;
    m_server.Motions().Clear(); // a window is only in one of them
    auto& renderer = m_server.GetSceneRenderer();
    m_isShown = true;
    m_last = Clock::now();
    for (auto const& each : m_server.Toplevels()) {
        auto* window = each.get();
        auto const known = std::find_if(m_windows.begin(), m_windows.end(), [&](auto const& covered) { return covered->window == window; });
        if (known != m_windows.end()) {
            (*known)->goal = window == only ? 0 : 1;
            continue;
        }
        auto const frame = window->FrameBox();
        if (!window->IsVisible() || window == only || wlr_box_empty(&frame))
            continue;
        auto* tree = window->Tree();
        auto covered = std::make_unique<Covered>();
        covered->window = window;
        covered->hidden = &tree->node;
        covered->picture = std::make_shared<Picture>(renderer, std::vector { tree }, window->PictureArea());
        covered->sheet = std::make_unique<GlassSheet>(m_server, tree->node.parent);
        covered->node = std::make_unique<PictureNode>(renderer, tree->node.parent, covered->picture);
        wlr_scene_node_place_above(covered->sheet->Node(), &tree->node);
        wlr_scene_node_place_above(covered->node->Node(), covered->sheet->Node());
        renderer.SetHidden(covered->hidden, true);
        m_windows.push_back(std::move(covered));
    }
    bool isThere = false;
    for (auto const& front : m_fronts) {
        front->goal = front->window == only ? 1 : 0;
        isThere = isThere || front->window == only;
    }
    if (only && !isThere && only->IsMapped()) {
        auto front = std::make_unique<Front>();
        front->window = only;
        front->picture = std::make_shared<Picture>(renderer, std::vector { only->Tree() }, only->PictureArea());
        // One that is minimized gives no new pictures.
        auto const* output = m_server.OutputUnderCursor();
        bool const isGood = only->IsVisible() || (output && front->picture->Freeze(output->Area(), output->Handle()->scale, true));
        front->node = std::make_unique<PictureNode>(renderer, m_server.LayerTree(Layer::WindowsOnTop), front->picture);
        if (isGood)
            m_fronts.push_back(std::move(front));
    }
    m_server.DamageScreens();
    Advance();
}

void Peek::Hide()
{
    if (!std::exchange(m_isShown, false))
        return;
    m_last = Clock::now();
    for (auto const& covered : m_windows)
        covered->goal = 0;
    for (auto const& front : m_fronts)
        front->goal = 0;
    Advance();
}

void Peek::Advance()
{
    if (m_windows.empty() && m_fronts.empty())
        return;
    double const step = Since(m_last) / s_peekTime;
    auto const move = [&](double& level, double goal) { level = level < goal ? std::min(goal, level + step) : std::max(goal, level - step); };
    bool isDone = false;
    bool isMoving = false;
    for (auto& covered : m_windows) {
        move(covered->level, covered->goal);
        isMoving = isMoving || covered->level != covered->goal;
        if (covered->level <= 0 && covered->goal <= 0) {
            m_server.GetSceneRenderer().SetHidden(covered->hidden, false);
            covered.reset();
            isDone = true;
            continue;
        }
        covered->picture->SetArea(covered->window->PictureArea());
        covered->node->Update(PlaceOf(*covered->window), 1 - covered->level);
        covered->sheet->Update(covered->window->FrameBox(), covered->level);
    }
    std::erase(m_windows, nullptr);
    for (auto& front : m_fronts) {
        move(front->level, front->goal);
        isMoving = isMoving || front->level != front->goal;
        if (front->level <= 0 && front->goal <= 0) {
            front.reset();
            isDone = true;
            continue;
        }
        front->node->Update(PlaceOf(*front->window), front->level);
    }
    std::erase(m_fronts, nullptr);
    if (isDone || isMoving)
        m_server.DamageScreens();
    if (!m_windows.empty() || !m_fronts.empty())
        wl_event_source_timer_update(m_timer, s_refresh);
}

void Peek::Forget(Toplevel const& window)
{
    for (auto const& covered : m_windows) {
        if (covered->window == &window)
            m_server.GetSceneRenderer().SetHidden(covered->hidden, false);
    }
    bool const isAny = std::erase_if(m_windows, [&](auto const& covered) { return covered->window == &window; }) + std::erase_if(m_fronts, [&](auto const& front) { return front->window == &window; }) > 0;
    if (isAny)
        m_server.DamageScreens();
}

void Peek::Clear()
{
    m_isShown = false;
    if (m_windows.empty() && m_fronts.empty())
        return;
    for (auto const& covered : m_windows)
        m_server.GetSceneRenderer().SetHidden(covered->hidden, false);
    m_windows.clear();
    m_fronts.clear();
    m_server.DamageScreens();
}

// Snap

SnapPreview::SnapPreview(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              static_cast<SnapPreview*>(data)->Advance();
              return 0;
          },
          this))
{
}

SnapPreview::~SnapPreview()
{
    Clear();
    wl_event_source_remove(m_timer);
}

void SnapPreview::DrawRipple(double progress)
{
    static constexpr int radius = 40;
    static constexpr int size = 2 * radius + 1;
    if (progress >= 1) {
        if (m_ripple)
            wlr_scene_node_destroy(&m_ripple->node); // calls the listener
        return;
    }
    if (!m_ripple) {
        m_ripple = wlr_scene_buffer_create(m_server.LayerTree(Layer::Overlay), nullptr);
        m_ripple->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
        m_rippleDestroy.Connect(m_ripple->node.events.destroy, [this](void*) {
            m_rippleDestroy.Disconnect();
            m_ripple = nullptr;
        });
    }
    wlr_scene_node_set_position(&m_ripple->node, m_pointerX - radius, m_pointerY - radius);
    SetPixels(m_ripple, size, size, [&](std::uint32_t* pixels) {
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                double const distance = std::hypot(x - radius, y - radius);
                // The second ring follows the first.
                double strength = 0;
                for (double const late : { 0.0, 0.3 }) {
                    double const part = std::clamp((progress - late) / (1 - late), 0.0, 1.0);
                    if (part <= 0)
                        continue;
                    double const at = (radius - 4) * (1 - (1 - part) * (1 - part));
                    double const away = (distance - at) / 2.6;
                    strength = std::max(strength, std::exp(-away * away) * (1 - part));
                }
                auto const alpha = std::uint32_t(std::lround(255 * std::clamp(strength, 0.0, 1.0)));
                pixels[y * size + x] = alpha << 24 | alpha * 225 / 255 << 16 | alpha * 243 / 255 << 8 | alpha;
            }
        }
    });
}

void SnapPreview::MoveTo(wlr_box const& target, Toplevel const& below, int pointerX, int pointerY)
{
    bool const isNew = !wlr_box_empty(&target);
    if (!m_server.HasGlass() || (isNew ? !m_leaves && m_sheet && wlr_box_equal(&target, &m_target) : !m_sheet || m_leaves))
        return;
    m_last = Clock::now();
    m_leaves = !isNew;
    m_from = below.FrameBox();
    if (isNew) {
        m_target = target;
        if (!m_sheet) {
            m_sheet = std::make_unique<GlassSheet>(m_server, below.Tree()->node.parent);
            m_progress = 0;
        }
        wlr_scene_node_place_below(m_sheet->Node(), &below.Tree()->node);
        m_pointerX = pointerX;
        m_pointerY = pointerY;
        m_rippleProgress = 0;
    }
    Advance();
}

void SnapPreview::Clear()
{
    m_sheet.reset();
    DrawRipple(1);
    m_rippleProgress = 1;
}

void SnapPreview::Advance()
{
    if (!m_sheet)
        return;
    double const passed = Since(m_last);
    double const step = passed / s_snapTime;
    double const before = m_progress;
    if (m_rippleProgress < 1) {
        m_rippleProgress = std::min(1.0, m_rippleProgress + passed / s_rippleTime);
        DrawRipple(m_rippleProgress);
    }
    m_progress = std::clamp(m_progress + (m_leaves ? -step : step), 0.0, 1.0);
    if (m_leaves && m_progress <= 0) {
        Clear();
        return;
    }
    double const part = 1 - (1 - m_progress) * (1 - m_progress);
    auto const between = [&](int from, int to) { return int(std::lround(from + (to - from) * part)); };
    wlr_box const goal { m_target.x + s_margin, m_target.y + s_margin, m_target.width - 2 * s_margin, m_target.height - 2 * s_margin };
    int const left = between(m_from.x, goal.x);
    int const top = between(m_from.y, goal.y);
    m_sheet->Update({ left, top, between(m_from.x + m_from.width, goal.x + goal.width) - left, between(m_from.y + m_from.height, goal.y + goal.height) - top }, part);
    if (m_progress != before || m_progress < 1 || m_rippleProgress < 1)
        wl_event_source_timer_update(m_timer, 16);
}

}
