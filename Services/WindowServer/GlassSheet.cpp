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
static constexpr double s_snapTime = 250; // of the sheet and of the light at the pointer, filmed in slow motion
static constexpr double s_snapBackTime = 200;
static constexpr int s_refresh = 33;
static constexpr int s_corner = 16; // of the outline that isn't stretched
static constexpr int s_first = 40;  // the sheet begins as a square of this size around the pointer

static double Since(Clock::time_point& last)
{
    auto const now = Clock::now();
    auto const before = std::exchange(last, now);
    return std::chrono::duration<double, std::milli>(now - before).count() / WindowMotions::Slowness();
}

GlassSheet::GlassSheet(Server& server, wlr_scene_tree* parent, Kind kind)
    : m_server(server)
    , m_kind(kind)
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
    DrawShadow(canvas, frame, server.CurrentTheme(), kind == Kind::Snap ? WindowState::Active : WindowState::Inactive);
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
    glass.tint = { 1, 1, 1, m_kind == Kind::Snap ? 0 : float(0.04 * opacity) };
    glass.stripes = float(tint.stripes * opacity);
    glass.parallax = m_kind == Kind::Snap ? 0 : float(Parallax);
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

void Peek::Show(Toplevel* only, bool isCycling)
{
    if (!m_server.HasGlass() || !m_server.GetSceneRenderer().CanDrawPictures() || m_server.IsCycling() != isCycling || m_server.IsEnding())
        return;
    m_server.Motions().Clear(); // a window is only in one of them
    auto& renderer = m_server.GetSceneRenderer();
    m_isShown = true;
    m_only = only;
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
        covered->sheet = std::make_unique<GlassSheet>(m_server, tree->node.parent, GlassSheet::Kind::Peek);
        covered->node = std::make_unique<PictureNode>(renderer, tree->node.parent, covered->picture);
        wlr_scene_node_place_above(covered->node->Node(), &tree->node);
        renderer.SetHidden(covered->hidden, true);
        m_windows.push_back(std::move(covered));
    }
    bool isThere = false;
    for (auto const& front : m_fronts) {
        front->goal = front->window == only ? 1 : 0;
        isThere = isThere || front->window == only;
    }
    // One that is on the screen already shows itself, once those above it are glass. A second
    // picture of it would make its translucent frame brighter.
    if (only && !isThere && only->IsMapped() && !only->IsVisible()) {
        auto front = std::make_unique<Front>();
        front->window = only;
        front->picture = std::make_shared<Picture>(renderer, std::vector { only->Tree() }, only->PictureArea());
        // One that is minimized gives no new pictures.
        auto const* output = m_server.OutputUnderCursor();
        bool const isGood = output && front->picture->Freeze(output->Area(), output->Handle()->scale, true);
        front->node = std::make_unique<PictureNode>(renderer, m_server.LayerTree(Layer::WindowsOnTop), front->picture);
        if (isGood)
            m_fronts.push_back(std::move(front));
    }
    Arrange(only);
    m_server.DamageScreens();
    Advance();
}

// Whether the first of two is drawn after the other
static bool IsAbove(wlr_scene_node* node, wlr_scene_node* other)
{
    auto const ancestors = [](wlr_scene_node* from) {
        std::vector<wlr_scene_node*> path;
        for (; from; from = from->parent ? &from->parent->node : nullptr)
            path.insert(path.begin(), from);
        return path;
    };
    auto const a = ancestors(node);
    auto const b = ancestors(other);
    std::size_t same = 0;
    while (same < a.size() && same < b.size() && a[same] == b[same])
        ++same;
    if (same == 0 || same >= a.size() || same >= b.size())
        return false;
    wlr_scene_node* sibling = nullptr;
    wl_list_for_each(sibling, &a[same]->parent->children, link)
    {
        if (sibling == a[same] || sibling == b[same])
            return sibling == b[same];
    }
    return false;
}

// The glass of the windows above the one to look at lies below it, and that of all
// others where they are.
void Peek::Arrange(Toplevel* only)
{
    auto* seen = only && only->IsVisible() ? &only->Tree()->node : nullptr;
    for (auto const& covered : m_windows) {
        auto* sheet = covered->sheet->Node();
        if (!sheet)
            continue;
        bool const isBelow = seen && covered->hidden != seen && IsAbove(covered->hidden, seen);
        auto* beside = isBelow ? seen : covered->hidden;
        if (sheet->parent != beside->parent)
            wlr_scene_node_reparent(sheet, beside->parent);
        isBelow ? wlr_scene_node_place_below(sheet, seen) : wlr_scene_node_place_above(sheet, covered->hidden);
    }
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
    // There is nothing left to look at.
    if (m_only == &window) {
        m_only = nullptr;
        Hide();
    }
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

// A soft disc with a bright rim, which grows evenly
void SnapPreview::DrawRipple(double progress)
{
    static constexpr int radius = 36;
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
    double const rim = 6 + 23 * progress;
    double const strength = progress < 0.45 ? progress / 0.45 : (1 - progress) / 0.55;
    SetPixels(m_ripple, size, size, [&](std::uint32_t* pixels) {
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                double const away = std::hypot(x - radius, y - radius) - rim;
                double const line = std::clamp(1.5 - std::abs(away), 0.0, 1.0);
                double const inside = std::clamp(0.5 - away, 0.0, 1.0) * 0.35;
                double const glow = away > 0 ? 0.45 * std::exp(-away / 2) : 0;
                double const white = std::max(line, inside);
                double const all = strength * std::max(white, glow);
                double const light = strength * white;
                auto const channel = [&](double of) { return std::uint32_t(std::lround(255 * std::clamp(light + (all - light) * of, 0.0, 1.0))); };
                pixels[y * size + x] = channel(1) << 24 | channel(0.45) << 16 | channel(0.75) << 8 | channel(1);
            }
        }
    });
}

// The sheet ends before the edges of the screen, and close to its middle.
wlr_box SnapPreview::Goal() const
{
    auto const* output = m_server.OutputUnderCursor();
    auto const screen = output ? output->Area() : m_target;
    int const left = m_target.x <= screen.x ? 8 : 0;
    int const right = m_target.x + m_target.width >= screen.x + screen.width ? 8 : 0;
    return { m_target.x + left, m_target.y + 8, m_target.width - left - right, m_target.height - 16 };
}

void SnapPreview::MoveTo(wlr_box const& target, Toplevel const& below, int pointerX, int pointerY)
{
    bool const isNew = !wlr_box_empty(&target);
    if (!m_server.HasGlass() || (isNew ? !m_leaves && m_sheet && wlr_box_equal(&target, &m_target) : !m_sheet || m_leaves))
        return;
    m_last = Clock::now();
    m_leaves = !isNew;
    m_progress = 0;
    if (isNew) {
        m_target = target;
        if (!m_sheet) {
            m_sheet = std::make_unique<GlassSheet>(m_server, below.Tree()->node.parent, GlassSheet::Kind::Snap);
            m_now = { pointerX - s_first / 2, pointerY - s_first / 2, s_first, s_first };
        }
        wlr_scene_node_place_below(m_sheet->Node(), &below.Tree()->node);
        m_pointerX = pointerX;
        m_pointerY = pointerY;
    } else {
        m_target = below.FrameBox();
    }
    m_from = m_now;
    Advance();
}

void SnapPreview::Clear()
{
    m_sheet.reset();
    DrawRipple(1);
}

void SnapPreview::Advance()
{
    if (!m_sheet)
        return;
    double const before = m_progress;
    m_progress = std::min(1.0, m_progress + Since(m_last) / (m_leaves ? s_snapBackTime : s_snapTime));
    if (m_leaves && m_progress >= 1) {
        Clear();
        return;
    }
    DrawRipple(m_leaves ? 1 : m_progress);
    auto const goal = m_leaves ? m_target : Goal();
    auto const between = [&](int from, int to) { return int(std::lround(from + (to - from) * m_progress)); };
    m_now.x = between(m_from.x, goal.x);
    m_now.y = between(m_from.y, goal.y);
    m_now.width = between(m_from.x + m_from.width, goal.x + goal.width) - m_now.x;
    m_now.height = between(m_from.y + m_from.height, goal.y + goal.height) - m_now.y;
    m_sheet->Update(m_now, m_leaves ? 1 - m_progress : 1);
    if (m_progress != before || m_progress < 1)
        wl_event_source_timer_update(m_timer, 16);
}

}
