// SPDX-License-Identifier: BSD-2-Clause
#include "WindowMotion.h"

#include "Output.h"
#include "Server.h"
#include "Toplevel.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace Vitre {

using Clock = std::chrono::steady_clock;

// VITRE_TEST_SLOW_MOTION=20 shows them that much slower, like the hidden switch
// that Windows has for it.
double WindowMotions::Slowness()
{
    static double const s_slowness = [] {
        auto const* test = std::getenv("VITRE_TEST_SLOW_MOTION");
        return test ? std::clamp(std::atof(test), 1.0, 100.0) : 1.0;
    }();
    return s_slowness;
}

static Area ToArea(wlr_box const& box) { return { double(box.x), double(box.y), double(box.width), double(box.height) }; }

struct WindowMotions::Moving {
    Kind kind;
    Toplevel* window; // null once only the picture is left
    Toplevel const* former { nullptr }; // whose it was, only to compare
    bool wasInFront { false };
    bool isInFront { false };
    wlr_scene_node* hidden { nullptr };
    std::shared_ptr<Picture> picture;
    std::unique_ptr<PictureNode> node;
    Area screen;
    wlr_box from; // of the frame, or of its button in the taskbar
    wlr_box to;
    wlr_box frozen {}; // where the frame was in a picture that stays
    Point origin; // of the window's tree
    double begin { 0 };
    std::optional<Clock::time_point> start; // with the first picture of the screen

    double Time() const
    {
        return kind == Kind::Open ? Motion::OpenTime : kind == Kind::Close ? Motion::CloseTime : Motion::MinimizeTime;
    }
    double Progress(Clock::time_point now) const
    {
        return begin + (start ? std::chrono::duration<double, std::milli>(now - *start).count() / Time() / Slowness() : 0);
    }
};

WindowMotions::WindowMotions(Server& server)
    : m_server(server)
    , m_timer(wl_event_loop_add_timer(
          wl_display_get_event_loop(server.Display()), [](void* data) {
              static_cast<WindowMotions*>(data)->Advance();
              return 0;
          },
          this))
{
}

WindowMotions::~WindowMotions()
{
    Clear();
    wl_event_source_remove(m_timer);
}

bool WindowMotions::ArePossible() const { return !m_isPaused && m_server.AnimatesWindows() && m_server.HasGlass() && m_server.GetSceneRenderer().CanDrawPictures() && !m_server.IsEnding(); }

bool WindowMotions::Start(Toplevel& window, Kind kind, wlr_box const& from, wlr_box const& to, double progress)
{
    auto const frame = window.FrameBox();
    auto const* output = m_server.OutputAt(frame.x + frame.width / 2, frame.y + frame.height / 2);
    if (!output)
        output = m_server.OutputUnderCursor();
    if (!ArePossible() || !output || wlr_box_empty(&frame))
        return false;
    auto const screen = output->Area();
    auto moving = std::make_unique<Moving>();
    moving->kind = kind;
    moving->window = &window;
    moving->screen = ToArea(screen);
    moving->from = from;
    moving->to = to;
    moving->begin = progress;
    auto* tree = window.Tree();
    auto& renderer = m_server.GetSceneRenderer();
    moving->picture = std::make_shared<Picture>(renderer, std::vector { tree }, window.PictureArea());
    if (kind == Kind::Close || kind == Kind::Minimize) {
        moving->frozen = frame;
        moving->origin = { double(window.X()), double(window.Y()) };
        if (!moving->picture->Freeze(screen, output->Handle()->scale, kind == Kind::Close))
            return false;
        moving->window = kind == Kind::Close ? nullptr : &window;
        moving->node = std::make_unique<PictureNode>(renderer, tree->node.parent, moving->picture);
        wlr_scene_node_place_above(moving->node->Node(), &tree->node);
        moving->former = &window;
        auto const& others = m_server.Toplevels();
        moving->wasInFront = m_server.FocusedToplevel() == &window || std::none_of(others.begin(), others.end(), [&](auto const& other) { return other.get() != &window && other->IsVisible(); });
    } else {
        moving->node = std::make_unique<PictureNode>(renderer, tree, moving->picture);
        moving->hidden = &tree->node;
        renderer.SetHidden(moving->hidden, true);
    }
    Show(*moving, progress);
    m_moving.push_back(std::move(moving));
    m_server.DamageScreens();
    wl_event_source_timer_update(m_timer, 100);
    return true;
}

void WindowMotions::Open(Toplevel& window)
{
    Forget(window);
    Start(window, Kind::Open, {}, {});
}

void WindowMotions::Close(Toplevel& window)
{
    Forget(window);
    Start(window, Kind::Close, {}, {});
}

bool WindowMotions::Minimize(Toplevel& window, wlr_box const& button)
{
    double const before = Forget(window, Kind::Restore);
    return !wlr_box_empty(&button) && Start(window, Kind::Minimize, window.FrameBox(), button, before > 0 ? 1 - before : 0);
}

bool WindowMotions::Restore(Toplevel& window, wlr_box const& button)
{
    double const before = Forget(window, Kind::Minimize);
    return !wlr_box_empty(&button) && Start(window, Kind::Restore, button, window.FrameBox(), before > 0 ? 1 - before : 0);
}

void WindowMotions::ToFront(Toplevel const& former)
{
    for (auto const& moving : m_moving) {
        if (moving->former == &former)
            moving->isInFront = moving->wasInFront;
    }
    KeepInFront();
}

void WindowMotions::KeepInFront()
{
    for (auto const& moving : m_moving) {
        if (moving->isInFront && moving->node->Node())
            wlr_scene_node_raise_to_top(moving->node->Node());
    }
}

bool WindowMotions::Show(Moving& moving, double progress)
{
    if (progress >= 1 || !moving.node->Node())
        return false;
    auto frame = moving.frozen;
    if (moving.hidden) {
        frame = moving.window->FrameBox();
        moving.origin = { double(moving.window->X()), double(moving.window->Y()) };
        moving.picture->SetArea(moving.window->PictureArea()); // the program may have changed its size
    }
    if (wlr_box_empty(&frame))
        return true;
    auto const look = [&]() -> Motion::Look {
        switch (moving.kind) {
        case Kind::Open:
            return Motion::Open(ToArea(frame), progress);
        case Kind::Close:
            return Motion::Close(ToArea(frame), progress);
        case Kind::Minimize:
            return Motion::Minimize(ToArea(frame), ToArea(moving.to), progress);
        case Kind::Restore:
            break;
        }
        return Motion::Minimize(ToArea(frame), ToArea(moving.from), 1 - progress);
    }();
    // The picture has the shadow, too, and is within the tree of its window as
    // long as that is there.
    auto area = moving.picture->Area();
    area.x += moving.origin.x;
    area.y += moving.origin.y;
    auto quad = Perspective(look.quad).Of(ToArea(frame), ToArea(area));
    int parentX = 0;
    int parentY = 0;
    if (moving.hidden)
        wlr_scene_node_coords(moving.hidden, &parentX, &parentY);
    for (auto& point : quad) {
        point.x -= parentX;
        point.y -= parentY;
    }
    moving.node->Update(quad, look.opacity);
    return true;
}

void WindowMotions::Advance()
{
    if (m_moving.empty())
        return;
    auto const now = Clock::now();
    bool isDone = false;
    for (auto& moving : m_moving) {
        if (!moving->start)
            moving->start = now;
        if (Show(*moving, moving->Progress(now)))
            continue;
        if (moving->hidden)
            m_server.GetSceneRenderer().SetHidden(moving->hidden, false);
        moving.reset();
        isDone = true;
    }
    std::erase(m_moving, nullptr);
    if (isDone)
        m_server.DamageScreens();
    if (!m_moving.empty())
        wl_event_source_timer_update(m_timer, 100);
}

double WindowMotions::Forget(Toplevel const& window, Kind before)
{
    auto const it = std::find_if(m_moving.begin(), m_moving.end(), [&](auto const& moving) { return moving->window == &window; });
    if (it == m_moving.end())
        return 0;
    double const progress = (*it)->kind == before ? std::min(1.0, (*it)->Progress(Clock::now())) : 0;
    if ((*it)->hidden)
        m_server.GetSceneRenderer().SetHidden((*it)->hidden, false);
    m_moving.erase(it);
    m_server.DamageScreens();
    return progress;
}

void WindowMotions::Forget(Toplevel const& window) { Forget(window, Kind::Open); }

void WindowMotions::Clear()
{
    for (auto const& moving : m_moving) {
        if (moving->hidden)
            m_server.GetSceneRenderer().SetHidden(moving->hidden, false);
    }
    if (!m_moving.empty())
        m_server.DamageScreens();
    m_moving.clear();
}

}
