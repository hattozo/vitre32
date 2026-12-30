// SPDX-License-Identifier: BSD-2-Clause
#include "Curtain.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Monitors.h"
#include "Output.h"
#include "PixelBuffer.h"
#include "Server.h"
#include "SessionLock.h"
#include "Toplevel.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <drm_fourcc.h>
#include <utility>

namespace Vitre {

static constexpr int Step = 15;
static constexpr int LookAgain = 20;
static constexpr int LongestStart = 15000; // something may be wrong, which has to be seen
static constexpr int LongestGreeting = 60000; // which can be seen, unlike the darkness
static constexpr int ShortestGreeting = 1000;
static constexpr int LongestReturn = 4000;
static constexpr int Settling = 150;       // until all of it is drawn
static constexpr int LongestWait = 5000;   // for a program that closed it and is gone

static std::int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Curtain::Greeting {
    WelcomePicture welcome;
    wlr_scene_rect* ground; // for all other screens
    wlr_scene_buffer* picture;
    wlr_scene_buffer* ring;
    int frame { -1 };
};

Curtain::Curtain(Server& server)
    : m_server(server)
{
    float const clear[4] = { 0, 0, 0, 0 };
    m_black = wlr_scene_rect_create(server.LayerTree(Layer::Curtain), 1, 1, clear);
    wlr_scene_node_set_enabled(&m_black->node, false);
    m_timer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<Curtain*>(data)->Tick();
        return 0; }, this);
}

Curtain::~Curtain() { wl_event_source_remove(m_timer); }

bool Curtain::IsWanted() const { return m_server.AnimatesWindows() && XdgPaths::IsSince("Vista"); }

void Curtain::Begin()
{
    // Windows 2000 has none.
    if (XdgPaths::IsSince("XP") && !std::getenv("VITRE_NESTED")) {
        if (auto welcome = WelcomePicture::Load(WelcomePicture::File(), std::getenv("VITRE_TEST_WELCOME"))) {
            float const black[4] = { 0, 0, 0, 1 };
            auto* tree = m_server.LayerTree(Layer::Curtain);
            m_greeting = std::make_unique<Greeting>(Greeting { std::move(*welcome), wlr_scene_rect_create(tree, 1, 1, black), wlr_scene_buffer_create(tree, nullptr), wlr_scene_buffer_create(tree, nullptr) });
            auto const& picture = m_greeting->welcome;
            SetPixels(m_greeting->picture, picture.width, picture.height, [&](std::uint32_t* pixels) { std::memcpy(pixels, picture.pixels.data(), picture.pixels.size() * 4); });
            m_greeting->welcome.pixels = {};
            wlr_scene_node_raise_to_top(&m_black->node);
            OutputsChanged();
            TurnRing();
        }
    }
    if (!IsWanted() && !m_greeting)
        return;
    m_isBeginning = true;
    m_goal = 1;
    m_begin = Now();
    m_until = m_begin + (m_greeting ? LongestGreeting : LongestStart);
    if (m_greeting) {
        m_begin -= m_greeting->welcome.age;
        m_level = 1; // the pointer is not to be seen either
        Show(1);
        wlr_scene_node_set_enabled(&m_black->node, false);
    } else {
        Show(1);
    }
    wl_event_source_timer_update(m_timer, LookAgain);
}

// As large as it can be on a screen of another size
static wlr_box Fitted(WelcomePicture const& picture, wlr_box const& area)
{
    double const scale = std::min(double(area.width) / picture.width, double(area.height) / picture.height);
    int const width = int(std::lround(picture.width * scale)), height = int(std::lround(picture.height * scale));
    return { area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height };
}

void Curtain::PaintFirst(wlr_output* output, wlr_output_state& state)
{
    if (!m_greeting || !m_isBeginning || m_greeting->welcome.output != output->name || !m_greeting->picture->buffer)
        return;
    int width = output->width, height = output->height;
    if (state.committed & WLR_OUTPUT_STATE_MODE) {
        width = state.mode_type == WLR_OUTPUT_STATE_MODE_FIXED ? state.mode->width : state.custom_mode.width;
        height = state.mode_type == WLR_OUTPUT_STATE_MODE_FIXED ? state.mode->height : state.custom_mode.height;
    }
    auto* texture = width > 0 && height > 0 ? wlr_texture_from_buffer(m_server.Renderer(), m_greeting->picture->buffer) : nullptr;
    if (!texture)
        return;
    if (auto* pass = wlr_output_begin_render_pass(output, &state, nullptr)) {
        wlr_render_rect_options ground {};
        ground.box = { 0, 0, width, height };
        ground.color = { 0, 0, 0, 1 };
        wlr_render_pass_add_rect(pass, &ground);
        wlr_render_texture_options shown {};
        shown.texture = texture;
        shown.dst_box = Fitted(m_greeting->welcome, ground.box);
        wlr_render_pass_add_texture(pass, &shown);
        wlr_render_pass_submit(pass);
        // The screen would show it before the graphics card is done with it. Reading a pixel
        // waits for that.
        if (auto* drawn = state.buffer ? wlr_texture_from_buffer(m_server.Renderer(), state.buffer) : nullptr) {
            std::uint32_t pixel = 0;
            wlr_texture_read_pixels_options const options { .data = &pixel, .format = DRM_FORMAT_ARGB8888, .stride = 4, .dst_x = 0, .dst_y = 0, .src_box = { width - 1, height - 1, 1, 1 } };
            wlr_texture_read_pixels(drawn, &options);
            wlr_texture_destroy(drawn);
        }
    }
    wlr_texture_destroy(texture);
}

// Where it was, or on the main screen. That can have another size than for the login screen.
void Curtain::PlaceGreeting()
{
    auto const& picture = m_greeting->welcome;
    auto const* output = m_server.GetMonitors().Main();
    for (auto const& each : m_server.Outputs()) {
        if (picture.output == each->Handle()->name)
            output = each.get();
    }
    if (!output)
        return;
    auto const area = output->Area();
    if (area.width <= 0 || area.height <= 0)
        return;
    auto const [x, y, width, height] = Fitted(picture, area);
    double const scale = double(width) / picture.width;
    wlr_scene_node_set_position(&m_greeting->picture->node, x, y);
    wlr_scene_buffer_set_dest_size(m_greeting->picture, width, height);
    if (picture.ringSize <= 0)
        return;
    int const size = std::max(1, int(std::lround(picture.ringSize * scale)));
    wlr_scene_node_set_position(&m_greeting->ring->node, x + int(std::lround(picture.ringX * scale)), y + int(std::lround(picture.ringY * scale)));
    wlr_scene_buffer_set_dest_size(m_greeting->ring, size, size);
}

void Curtain::TurnRing()
{
    auto const& picture = m_greeting->welcome;
    int const frame = WelcomePicture::Frame(picture.ringCount);
    if (picture.ringSize <= 0 || picture.ringCount <= 0 || std::exchange(m_greeting->frame, frame) == frame)
        return;
    auto const size = std::size_t(picture.ringSize) * std::size_t(picture.ringSize);
    SetPixels(m_greeting->ring, picture.ringSize, picture.ringSize, [&](std::uint32_t* pixels) { std::memcpy(pixels, picture.ring.data() + size * std::size_t(frame), size * 4); });
    PlaceGreeting(); // as the size is that of the picture again
}

void Curtain::EndGreeting()
{
    if (!m_greeting)
        return;
    wlr_scene_node_destroy(&m_greeting->ring->node);
    wlr_scene_node_destroy(&m_greeting->picture->node);
    wlr_scene_node_destroy(&m_greeting->ground->node);
    m_greeting.reset();
}

void Curtain::Leave()
{
    if (!IsWanted())
        return;
    EndGreeting();
    m_isBeginning = false;
    m_goal = 1;
    Show(1);
    wl_event_source_timer_update(m_timer, 0); // nobody sees it
    for (auto const& then : std::exchange(m_then, {}))
        then();
}

void Curtain::Return()
{
    if (!IsWanted())
        return;
    m_isBeginning = true;
    m_isReturning = true;
    m_readySince = 0;
    m_goal = 1;
    m_begin = Now();
    m_until = m_begin + LongestReturn;
    Show(1);
    wl_event_source_timer_update(m_timer, LookAgain);
}

// Something that covers the screen, or a window that wants an answer
bool Curtain::IsReady() const
{
    if (m_server.Lock().IsLocked())
        return m_server.Lock().HasSurface();
    if (m_isReturning && m_hadDesktop)
        return HasDesktop();
    auto const& windows = m_server.Toplevels();
    return HasDesktop() || std::any_of(windows.begin(), windows.end(), [](auto const& window) { return window->IsMapped(); });
}

bool Curtain::HasDesktop() const
{
    bool hasDesktop = false;
    bool hasPanel = false;
    for (auto const& surface : m_server.LayerSurfaces()) {
        auto const* handle = surface->Handle();
        if (!handle->surface->mapped)
            continue;
        hasDesktop = hasDesktop || handle->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
        hasPanel = hasPanel || handle->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }
    return hasDesktop && hasPanel;
}

void Curtain::Close(std::function<void()> then)
{
    if (!IsWanted()) {
        then();
        return;
    }
    m_then.push_back(std::move(then));
    m_hadDesktop = m_hadDesktop || HasDesktop();
    m_isBeginning = false;
    m_isDrawn = false;
    m_goal = 1;
    m_until = Now() + LongestWait;
    m_lastTick = Now();
    wl_event_source_timer_update(m_timer, 1);
}

void Curtain::Open(bool atOnce)
{
    // Until there is something to be seen, it stays closed.
    if (atOnce && m_isBeginning) {
        m_opensAtOnce = true;
        return;
    }
    if (m_goal == 0)
        return;
    m_isBeginning = false;
    m_goal = 0;
    m_server.TellOfDesktop(m_greeting && m_greeting->welcome.playsStart);
    EndGreeting();
    // A moment for the first picture of what is behind it
    m_lastTick = Now() + 60;
    wl_event_source_timer_update(m_timer, 60);
    m_server.GetInput().SetCursor("default");
    m_server.GetInput().Refresh();
}

void Curtain::Tick()
{
    auto const now = Now();
    if (m_greeting)
        TurnRing();
    if (m_isBeginning) {
        if (!IsReady())
            m_readySince = 0;
        else if (m_readySince == 0)
            m_readySince = now;
        bool const isReady = m_readySince > 0 && ((!m_isReturning && !m_greeting) || now - m_readySince >= Settling) && (!m_greeting || now - m_begin >= ShortestGreeting);
        if (isReady || now >= m_until) {
            // Only real screens show how long that is.
            Log(LogLevel::Info, "WindowServer", (m_greeting ? "\"Welcome\" was there for " : "The screen was dark for ") + std::to_string(now - m_begin) + " ms until the desktop was there");
            m_isReturning = false;
            m_readySince = 0;
            m_hadDesktop = m_hadDesktop || HasDesktop();
            // Since Windows Vista, "Welcome" turns dark first.
            if (m_greeting && IsWanted()) {
                m_isBeginning = false;
                m_isDrawn = false;
                Show(0);
                m_goal = 1;
                m_until = now + LongestWait;
                m_lastTick = now;
                m_then.push_back([this] { Open(); });
                wl_event_source_timer_update(m_timer, 1);
                return;
            }
            if (m_greeting) {
                m_server.TellOfDesktop(m_greeting->welcome.playsStart);
                EndGreeting();
                m_isBeginning = false;
                m_goal = 0;
                Show(0);
                m_server.GetInput().SetCursor("default");
                m_server.GetInput().Refresh();
                return;
            }
            Open();
            if (std::exchange(m_opensAtOnce, false))
                m_level = Step / double(OpenTime); // the next tick takes the rest
        } else {
            wl_event_source_timer_update(m_timer, LookAgain);
        }
        return;
    }
    double const step = double(std::max<std::int64_t>(0, now - m_lastTick)) / (m_goal > 0 ? CloseTime : OpenTime);
    m_lastTick = std::max(now, m_lastTick);
    Show(m_goal > m_level ? std::min(m_goal, m_level + step) : std::max(m_goal, m_level - step));
    if (m_level != m_goal) {
        wl_event_source_timer_update(m_timer, Step);
        return;
    }
    if (m_goal == 0)
        return;
    // The last picture of a session has to be really dark, so it is drawn first.
    if (!std::exchange(m_isDrawn, true)) {
        wl_event_source_timer_update(m_timer, 40);
        return;
    }
    for (auto const& then : std::exchange(m_then, {}))
        then();
    // Nobody may be left to open it. A frozen picture is to stay.
    if (m_goal == 0)
        return;
    if (now >= m_until && !m_server.IsFrozen())
        Open();
    else
        wl_event_source_timer_update(m_timer, 250);
}

void Curtain::Show(double level)
{
    bool const wasDark = m_level >= 1;
    m_level = level;
    float const color[4] = { 0, 0, 0, float(level) };
    wlr_scene_rect_set_color(m_black, color);
    wlr_scene_node_set_enabled(&m_black->node, level > 0);
    if (level >= 1 && !wasDark)
        m_server.GetInput().HideCursor();
}

void Curtain::OutputsChanged()
{
    wlr_box all {};
    wlr_output_layout_get_box(m_server.OutputLayout(), nullptr, &all);
    wlr_scene_rect_set_size(m_black, std::max(1, all.width), std::max(1, all.height));
    wlr_scene_node_set_position(&m_black->node, all.x, all.y);
    if (m_greeting) {
        wlr_scene_rect_set_size(m_greeting->ground, std::max(1, all.width), std::max(1, all.height));
        wlr_scene_node_set_position(&m_greeting->ground->node, all.x, all.y);
        PlaceGreeting();
    }
}

}
