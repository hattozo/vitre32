// SPDX-License-Identifier: BSD-2-Clause
#include "Flip.h"

#include "GlassSheet.h"
#include "Output.h"
#include "PixelBuffer.h"
#include "Server.h"
#include "Toplevel.h"
#include "WindowMotion.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreTheme/GlassFrame.h>

#include <algorithm>

namespace Vitre {

static constexpr int s_refresh = 33; // milliseconds, for what changes in the windows
static constexpr int s_peekDelay = 750; // as filmed in Windows 7

static Area ToArea(wlr_box const& box) { return { double(box.x), double(box.y), double(box.width), double(box.height) }; }

// Of a window or, if it is null, of the desktop. Nothing is behind the taskbar.
static std::shared_ptr<Picture> PictureFor(Server& server, Toplevel const* window, wlr_box const& desktop)
{
    auto& renderer = server.GetSceneRenderer();
    if (!window)
        return std::make_shared<Picture>(renderer, std::vector { server.LayerTree(Layer::Background), server.LayerTree(Layer::Bottom) }, desktop);
    auto const frame = window->FrameBox();
    return std::make_shared<Picture>(renderer, std::vector { window->Tree() }, wlr_box { frame.x - window->X(), frame.y - window->Y(), frame.width, frame.height });
}

// Flip

struct Measures {
    int width; // of a picture at most
    int height;
    int step; // from one to the next
    int rowStep;
    int top; // above the pictures
};
static constexpr Measures s_vista { 80, 57, 96, 76, 53 }; // the step between rows is ours
static constexpr Measures s_seven { 102, 72, 118, 96, 52 };
static Measures const& Sizes()
{
    static bool const s_isSeven = XdgPaths::IsSince("7");
    return s_isSeven ? s_seven : s_vista;
}
static constexpr int s_margin = 15;
static constexpr int s_titleHeight = 44;
static constexpr int s_selection = 8; // around a picture
static constexpr int s_columns = 7;
static constexpr int s_rows = 3; // more windows than this make it wider

Flip::Flip(Server& server, std::vector<Toplevel*> windows, wlr_box const& screen, wlr_box const& usable)
    : m_server(server)
    , m_windows(std::move(windows))
    , m_screen(screen)
    , m_usable(usable)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Menu)))
    , m_glass(std::make_unique<GlassNode>(server.GetSceneRenderer(), m_tree))
    , m_below(wlr_scene_buffer_create(m_tree, nullptr))
    , m_icons(nullptr)
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              static_cast<Flip*>(data)->Refresh();
              return 0;
          },
          this))
{
    m_below->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    Arrange();
}

Flip::~Flip()
{
    wl_event_source_remove(m_timer);
    if (m_isPeeking)
        m_server.GetPeek().Hide();
    m_pictures.clear();
    m_glass.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

int Flip::Columns() const
{
    int const count = int(m_windows.size());
    int const fitting = std::max(1, (m_usable.width - 2 * s_margin + Sizes().step - Sizes().width) / Sizes().step);
    return std::min({ count, fitting, std::max(s_columns, (count + s_rows - 1) / s_rows) });
}

Rect Flip::CellOf(int index) const
{
    int const columns = Columns();
    return { s_margin + index % columns * Sizes().step, Sizes().top + index / columns * Sizes().rowStep, Sizes().width, Sizes().height };
}

void Flip::Arrange()
{
    int const count = int(m_windows.size());
    int const columns = Columns();
    int const rows = (count + columns - 1) / columns;
    m_size = { 0, 0, 2 * s_margin + (columns - 1) * Sizes().step + Sizes().width, Sizes().top + (rows - 1) * Sizes().rowStep + Sizes().height + s_margin };
    wlr_scene_node_set_position(&m_tree->node, m_screen.x + (m_screen.width - m_size.width) / 2, m_screen.y + (m_screen.height - m_size.height) / 2);

    auto const& theme = m_server.CurrentTheme();
    auto const tint = GlassFrame::TintOf(theme, WindowState::Active, false);
    Glass glass;
    glass.area = { 0, 0, m_size.width, m_size.height };
    glass.corner = GlassFrame::CornerRadius;
    glass.SetTint(tint);
    m_glass->Update(glass);

    m_pictures.clear();
    m_places.clear();
    for (int i = 0; i < count; ++i) {
        auto const* window = m_windows[std::size_t(i)];
        auto const size = window ? window->FrameBox() : m_usable;
        double const scale = std::min({ 1.0, double(Sizes().width) / std::max(1, size.width), double(Sizes().height) / std::max(1, size.height) });
        int const width = std::max(1, int(std::lround(size.width * scale)));
        int const height = std::max(1, int(std::lround(size.height * scale)));
        auto const cell = CellOf(i);
        m_places.push_back({ cell.x + (cell.width - width) / 2, cell.Bottom() - height, width, height });
        m_pictures.push_back(std::make_unique<PictureNode>(m_server.GetSceneRenderer(), m_tree, PictureFor(m_server, window, m_usable)));
    }
    // Above the pictures
    if (m_icons)
        wlr_scene_node_destroy(&m_icons->node);
    m_icons = wlr_scene_buffer_create(m_tree, nullptr);
    m_icons->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    SetPixels(m_icons, m_size.width, m_size.height, [&](std::uint32_t* pixels) {
        for (int i = 0; i < count; ++i) {
            auto const& place = m_places[std::size_t(i)];
            auto const* window = m_windows[std::size_t(i)];
            BlendIcon(pixels, m_size.width, m_size.height, { place.Right() - 30, place.Bottom() - 28, WindowIcons::LargeSize, WindowIcons::LargeSize },
                window ? window->LargeIcon() : m_server.Icons().LargeNamed("user-desktop"));
        }
    });
    Draw();
    Refresh();
}

// The light behind the title follows the letters here and is much weaker than that of
// titlebars: in Vista at most 0.64 of white. That of 7 is wider and has no such limit.
static void DrawSoftLight(std::uint32_t* pixels, int width, int height, Rect const& area, std::string const& title, TextRenderer const& text)
{
    bool const isSeven = XdgPaths::IsSince("7");
    int const half = isSeven ? 5 : 3; // of the mean below
    int const reach = 3 * half;
    float const most = isSeven ? 1 : 0.64f;
    float const strongest = isSeven ? 3.25f : 4;
    int const wide = area.width + 2 * reach;
    int const high = area.height + 2 * reach;
    std::vector<std::uint32_t> letters(std::size_t(wide) * std::size_t(high));
    text.Draw(letters.data(), wide, high, { reach, reach, area.width, area.height }, title, Color::FromRgb(0xffffff));
    std::vector<float> light(letters.size());
    for (std::size_t i = 0; i < letters.size(); ++i)
        light[i] = float(letters[i] >> 24) / 255;
    // Three times the mean of 7 or 11 pixels, in both directions
    auto const blur = [&](int count, int length, int step, int next) {
        std::vector<float> line(static_cast<std::size_t>(length));
        for (int i = 0; i < count; ++i) {
            for (int j = 0; j < length; ++j)
                line[std::size_t(j)] = light[std::size_t(i * next + j * step)];
            for (int j = 0; j < length; ++j) {
                float sum = 0;
                for (int k = std::max(0, j - half); k <= std::min(length - 1, j + half); ++k)
                    sum += line[std::size_t(k)];
                light[std::size_t(i * next + j * step)] = sum / float(2 * half + 1);
            }
        }
    };
    for (int i = 0; i < 3; ++i) {
        blur(high, wide, 1, wide);
        blur(wide, high, wide, 1);
    }
    for (int y = 0; y < high; ++y) {
        for (int x = 0; x < wide; ++x) {
            int const toX = area.x - reach + x;
            int const toY = area.y - reach + y;
            if (toX < 0 || toY < 0 || toX >= width || toY >= height)
                continue;
            float const strength = std::min(most, light[std::size_t(y * wide + x)] * strongest);
            auto& pixel = pixels[std::size_t(toY * width + toX)];
            std::uint32_t result = 0;
            for (int shift = 0; shift < 32; shift += 8)
                result |= std::uint32_t(float((pixel >> shift) & 0xff) * (1 - strength) + 255 * strength + 0.5f) << shift;
            pixel = result;
        }
    }
}

void Flip::Draw()
{
    using namespace GlassFrame;
    auto const& theme = m_server.CurrentTheme();
    auto const* skin = theme.GetSkin();
    int const width = m_size.width + ShadowLeft + ShadowRight;
    int const height = m_size.height + ShadowTop + ShadowBottom;
    wlr_scene_node_set_position(&m_below->node, -ShadowLeft, -ShadowTop);
    SetPixels(m_below, width, height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, width, height, width);
        auto const frame = m_size.Translated(ShadowLeft, ShadowTop);
        DrawShadow(canvas, frame, theme, WindowState::Active);
        DrawOutline(canvas, frame, theme);
        if (skin) {
            auto const cell = CellOf(m_selected).Translated(frame.x, frame.y);
            skin->Draw(canvas, { cell.x - s_selection, cell.y - s_selection, cell.width + 2 * s_selection - 1, cell.height + 2 * s_selection - 1 }, "alttab.blueframe");
            auto const around = skin->ContentMargins("alttab.thumbnailshadow");
            for (auto const& place : m_places)
                skin->Draw(canvas, { frame.x + place.x - around.left, frame.y + place.y - around.top, place.width + around.left + around.right, place.height + around.top + around.bottom }, "alttab.thumbnailshadow");
        }
        auto title = Selected() ? Selected()->Title() : Translated("Desktop");
        if (title.empty())
            title = Selected()->AppId();
        TextRenderer const text(theme, true, 16);
        Rect area { frame.x + s_margin, frame.y + 2, frame.width - 2 * s_margin, s_titleHeight };
        int const needed = std::min(area.width, text.Measure(title));
        area.x += (area.width - needed) / 2;
        area.width = needed;
        DrawSoftLight(pixels, width, height, area, title, text);
        text.Draw(pixels, width, height, area, title, Color::FromRgb(0));
    });
}

void Flip::Refresh()
{
    for (std::size_t i = 0; i < m_pictures.size(); ++i) {
        auto const& place = m_places[i];
        m_pictures[i]->Update(Motion::Flat({ double(place.x), double(place.y), double(place.width), double(place.height) }), 1);
    }
    if (!m_isPeeking && XdgPaths::IsSince("7") && std::chrono::steady_clock::now() - m_since >= std::chrono::milliseconds(s_peekDelay) * WindowMotions::Slowness()) {
        m_isPeeking = true;
        ShowSelected();
    }
    wl_event_source_timer_update(m_timer, s_refresh);
}

void Flip::ShowSelected()
{
    if (m_isPeeking)
        m_server.GetPeek().Show(Selected(), true);
}

void Flip::Move(int direction)
{
    int const count = int(m_windows.size());
    m_selected = (m_selected + direction + count) % count;
    Draw();
    ShowSelected();
}

bool Flip::Remove(Toplevel* window)
{
    auto const it = std::find(m_windows.begin(), m_windows.end(), window);
    if (it == m_windows.end())
        return true;
    int const index = int(it - m_windows.begin());
    m_windows.erase(it);
    if (m_windows.empty() || !m_windows.front())
        return false;
    if (m_selected > index || m_selected == int(m_windows.size()))
        --m_selected;
    Arrange();
    ShowSelected();
    return true;
}

bool Flip::SelectAt(double x, double y)
{
    double const left = x - m_tree->node.x;
    double const top = y - m_tree->node.y;
    for (int i = 0; i < int(m_windows.size()); ++i) {
        auto const cell = CellOf(i);
        if (left >= cell.x - s_selection && left < cell.Right() + s_selection && top >= cell.y - s_selection && top < cell.Bottom() + s_selection) {
            m_selected = i;
            return true;
        }
    }
    return false;
}

// Flip 3D

static constexpr double s_shade = 0.5;
static constexpr double s_furthest = 12; // what is behind that can't be seen

Flip3D::Flip3D(Server& server, std::vector<Toplevel*> const& windows, wlr_box const& screen, wlr_box const& usable)
    : m_server(server)
    , m_screen(screen)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Menu)))
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              static_cast<Flip3D*>(data)->Show(); // the windows may change
              return 0;
          },
          this))
{
    float const black[4] = { 0, 0, 0, 0 };
    for (auto const& output : server.Outputs()) {
        auto const area = output->Area();
        m_shades.push_back(wlr_scene_rect_create(m_tree, area.width, area.height, black));
        wlr_scene_node_set_position(&m_shades.back()->node, area.x, area.y);
    }
    for (auto* window : windows) {
        Entry entry;
        entry.window = window;
        entry.picture = PictureFor(server, window, usable);
        entry.node = std::make_unique<PictureNode>(server.GetSceneRenderer(), m_tree, entry.picture);
        entry.frame = window ? window->FrameBox() : usable;
        entry.isMinimized = !window || window->IsMinimized();
        entry.from = entry.to = double(m_entries.size());
        m_entries.push_back(std::move(entry));
    }
    server.Motions().Clear();
    HideWindows(true);
    Sort();
    Show();
}

Flip3D::~Flip3D()
{
    HideWindows(false);
    wl_event_source_remove(m_timer);
    m_entries.clear();
    wlr_scene_node_destroy(&m_tree->node);
}

void Flip3D::HideWindows(bool hide)
{
    auto& renderer = m_server.GetSceneRenderer();
    for (auto* node : std::exchange(m_hidden, {}))
        renderer.SetHidden(node, false);
    if (hide) {
        // All of them, also those that are not in the line
        for (auto const& window : m_server.Toplevels()) {
            m_hidden.push_back(&window->Tree()->node);
            renderer.SetHidden(m_hidden.back(), true);
        }
    }
    m_server.DamageScreens();
}

void Flip3D::Sort()
{
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it) {
        if (it->ghost && it->ghostTo > 0)
            wlr_scene_node_raise_to_top(it->ghost->Node());
        if (it->node->Node())
            wlr_scene_node_raise_to_top(it->node->Node());
    }
    for (auto const& entry : m_entries) {
        if (entry.ghost && entry.ghostTo <= 0)
            wlr_scene_node_raise_to_top(entry.ghost->Node());
    }
}

double Flip3D::Opened(Clock::time_point now) const
{
    double const time = m_begin ? std::chrono::duration<double, std::milli>(now - *m_begin).count() / Motion::FlipTime / WindowMotions::Slowness() : 0;
    return m_isLeaving ? std::max(0.0, m_openedAtBegin - time) : std::min(1.0, m_openedAtBegin + time);
}

double Flip3D::Stepped(Clock::time_point now) const
{
    if (!m_isStepping)
        return 1;
    return m_step ? std::min(1.0, std::chrono::duration<double, std::milli>(now - *m_step).count() / Motion::StepTime / WindowMotions::Slowness()) : 0;
}

void Flip3D::Show()
{
    // Its time begins with the first picture of the screen.
    auto const now = Clock::now();
    double const opened = Opened(now);
    double const stepped = Stepped(now);
    float const shade[4] = { 0, 0, 0, float(s_shade * opened) };
    for (auto* rect : m_shades)
        wlr_scene_rect_set_color(rect, shade);
    auto const screen = ToArea(m_screen);
    auto const visibleAt = [](double place) { return std::clamp(s_furthest - place, 0.0, 1.0); };
    for (auto& entry : m_entries) {
        double const place = entry.from + (entry.to - entry.from) * stepped;
        // What has no place on the screen fades where it stands, but the desktop
        // becomes as large as it is.
        double const near = entry.isMinimized && entry.window ? 1 : opened;
        double opacity = visibleAt(place) * (entry.fades ? stepped : 1);
        if (entry.isMinimized || (m_isLeaving && m_leavesToDesktop))
            opacity *= opened;
        entry.quad = Motion::Stack(ToArea(entry.frame), screen, place, near);
        entry.node->Update(entry.quad, opacity);
        if (entry.ghost && stepped < 1)
            entry.ghost->Update(Motion::Stack(ToArea(entry.frame), screen, entry.ghostFrom + (entry.ghostTo - entry.ghostFrom) * stepped, near), visibleAt(entry.ghostFrom) * (1 - stepped) * opened);
        else
            entry.ghost.reset();
    }
    if (!m_begin)
        m_begin = now;
    if (m_isStepping && !m_step)
        m_step = now;
    if (stepped >= 1)
        m_isStepping = false;
    m_isResting = opened >= 1 && !m_isLeaving && !m_isStepping;
    wl_event_source_timer_update(m_timer, s_refresh);
}

void Flip3D::Move(int direction)
{
    if (m_isLeaving || m_entries.size() < 2)
        return;
    auto const now = Clock::now();
    double const stepped = Stepped(now);
    for (auto& entry : m_entries) {
        entry.from += (entry.to - entry.from) * stepped;
        entry.fades = false;
        entry.ghost.reset();
    }
    double const last = double(m_entries.size()) - 1;
    bool const isForward = direction > 0;
    if (isForward)
        std::rotate(m_entries.begin(), m_entries.begin() + 1, m_entries.end());
    else
        std::rotate(m_entries.begin(), m_entries.end() - 1, m_entries.end());
    for (std::size_t i = 0; i < m_entries.size(); ++i)
        m_entries[i].to = double(i);
    auto& around = isForward ? m_entries.back() : m_entries.front();
    around.ghost = std::make_unique<PictureNode>(m_server.GetSceneRenderer(), m_tree, around.picture);
    around.ghostFrom = isForward ? 0 : last;
    around.ghostTo = isForward ? -1 : last + 1;
    around.from = isForward ? last + 1 : -1;
    around.fades = true;
    m_isStepping = true;
    m_step.reset();
    Sort();
    Show();
}

bool Flip3D::Remove(Toplevel* window)
{
    auto const it = std::find_if(m_entries.begin(), m_entries.end(), [&](Entry const& entry) { return entry.window == window; });
    auto const node = std::find(m_hidden.begin(), m_hidden.end(), &window->Tree()->node);
    if (node != m_hidden.end()) {
        m_server.GetSceneRenderer().SetHidden(*node, false);
        m_hidden.erase(node);
    }
    if (it == m_entries.end())
        return true;
    double const stepped = Stepped(Clock::now());
    m_entries.erase(it);
    if (m_entries.empty() || (m_entries.size() == 1 && !m_entries.front().window))
        return false;
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        m_entries[i].from += (m_entries[i].to - m_entries[i].from) * stepped;
        m_entries[i].to = double(i);
    }
    m_isStepping = true;
    m_step.reset();
    Show();
    return true;
}

bool Flip3D::SelectAt(double x, double y)
{
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        auto const& quad = m_entries[i].quad;
        bool isInside = true;
        for (std::size_t k = 0; k < 4; ++k) {
            auto const& a = quad[k];
            auto const& b = quad[(k + 1) % 4];
            isInside = isInside && (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x) >= 0;
        }
        if (!isInside)
            continue;
        std::rotate(m_entries.begin(), m_entries.begin() + std::ptrdiff_t(i), m_entries.begin() + std::ptrdiff_t(i) + 1);
        return true;
    }
    return false;
}

bool Flip3D::Leave()
{
    auto const now = Clock::now();
    m_openedAtBegin = Opened(now);
    m_begin.reset();
    m_isLeaving = true;
    m_leavesToDesktop = std::all_of(m_entries.begin(), m_entries.end(), [](Entry const& entry) { return !entry.window || entry.window->IsMinimized(); });
    for (auto& entry : m_entries) {
        entry.from += (entry.to - entry.from) * Stepped(now);
        entry.to = entry.from;
        entry.fades = false;
        entry.ghost.reset();
        // What was minimized and has been chosen comes to its place.
        if (entry.window) {
            entry.frame = entry.window->FrameBox();
            entry.isMinimized = !m_leavesToDesktop && entry.window->IsMinimized();
        }
    }
    m_isStepping = false;
    // As the windows will lie above each other
    std::stable_sort(m_entries.begin(), m_entries.end(), [&](Entry const& a, Entry const& b) {
        auto const rank = [&](Entry const& entry) { return entry.window ? m_server.RecencyOf(*entry.window) : 1 << 20; };
        return rank(a) < rank(b);
    });
    Sort();
    Show();
    return true;
}

bool Flip3D::IsDone() const { return !m_isLeaving || Opened(Clock::now()) <= 0; }

}
