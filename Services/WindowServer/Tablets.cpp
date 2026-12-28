// SPDX-License-Identifier: BSD-2-Clause
#include "Tablets.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Output.h"
#include "PixelBuffer.h"
#include "SessionLock.h"
#include "ShellProtocol.h"
#include "Toplevel.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <numbers>
#include <utility>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace Vitre {

static std::uint32_t Now()
{
    timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

Tablets::Tablets(Server& server, Input& input)
    : m_server(server)
    , m_input(input)
    , m_rings(server)
    , m_manager(wlr_tablet_v2_create(server.Display()))
{
    m_holdTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        auto& self = *static_cast<Tablets*>(data);
        if (!self.m_waiting.tool)
            return 0;
        if (std::exchange(self.m_waiting.isRight, true)) {
            self.StopWaiting(); // held for too long
            return 0;
        }
        wl_event_source_timer_update(self.m_holdTimer, self.m_pen.HoldDuration());
        return 0; }, this);
    auto& events = input.m_cursor->events;
    m_axis.Connect(events.tablet_tool_axis, [this](void* data) { Moved(*static_cast<wlr_tablet_tool_axis_event*>(data)); });
    m_proximity.Connect(events.tablet_tool_proximity, [this](void* data) { Near(*static_cast<wlr_tablet_tool_proximity_event*>(data)); });
    m_tip.Connect(events.tablet_tool_tip, [this](void* data) { Tip(*static_cast<wlr_tablet_tool_tip_event*>(data)); });
    m_button.Connect(events.tablet_tool_button, [this](void* data) { Button(*static_cast<wlr_tablet_tool_button_event*>(data)); });
}

Tablets::~Tablets()
{
    wl_event_source_remove(m_holdTimer);
}

void Tablets::Load(ConfigFile const& settings)
{
    m_pen = PenSettings::From(settings);
    if (m_near)
        ShowCursor(true, *m_near);
}

void Tablets::Add(wlr_input_device* device)
{
    if (device->type == WLR_INPUT_DEVICE_TABLET_PAD) {
        AddPad(device);
        return;
    }
    auto& tablet = *m_tablets.emplace_back(std::make_unique<Tablet>());
    tablet.device = device;
    tablet.tablet = wlr_tablet_create(m_manager, m_input.m_seat, device);
    tablet.destroy.Connect(device->events.destroy, [this, device](void*) {
        std::erase_if(m_tablets, [&](auto const& other) { return other->device == device; });
    });
    wlr_cursor_attach_input_device(m_input.m_cursor, device);
}

void Tablets::AddPad(wlr_input_device* device)
{
    auto& pad = *m_pads.emplace_back(std::make_unique<Pad>());
    pad.pad = wlr_tablet_pad_from_input_device(device);
    pad.forPrograms = wlr_tablet_pad_create(m_manager, m_input.m_seat, device);
    pad.button.Connect(pad.pad->events.button, [this, &pad](void* data) {
        auto const* event = static_cast<wlr_tablet_pad_button_event*>(data);
        m_server.NotifyActivity();
        if (!pad.entered)
            return;
        if (std::exchange(pad.mode, event->mode) != event->mode)
            wlr_tablet_v2_tablet_pad_notify_mode(pad.forPrograms, event->group, event->mode, event->time_msec);
        wlr_tablet_v2_tablet_pad_notify_button(pad.forPrograms, event->button, event->time_msec, zwp_tablet_pad_v2_button_state(event->state));
    });
    pad.ring.Connect(pad.pad->events.ring, [this, &pad](void* data) {
        auto const* event = static_cast<wlr_tablet_pad_ring_event*>(data);
        m_server.NotifyActivity();
        if (pad.entered)
            wlr_tablet_v2_tablet_pad_notify_ring(pad.forPrograms, event->ring, event->position, event->source == WLR_TABLET_PAD_RING_SOURCE_FINGER, event->time_msec);
    });
    pad.strip.Connect(pad.pad->events.strip, [this, &pad](void* data) {
        auto const* event = static_cast<wlr_tablet_pad_strip_event*>(data);
        m_server.NotifyActivity();
        if (pad.entered)
            wlr_tablet_v2_tablet_pad_notify_strip(pad.forPrograms, event->strip, event->position, event->source == WLR_TABLET_PAD_STRIP_SOURCE_FINGER, event->time_msec);
    });
    pad.destroy.Connect(device->events.destroy, [this, &pad](void*) {
        std::erase_if(m_pads, [&](auto const& other) { return other.get() == &pad; });
    });
    KeyboardFocusChanged(m_input.m_seat->keyboard_state.focused_surface);
}

// The keys of a tablet are a device of their own, but in the same group.
Tablets::Tablet* Tablets::TabletOf(Pad const& pad) const
{
    if (wlr_input_device_is_libinput(&pad.pad->base)) {
        auto const* group = libinput_device_get_device_group(wlr_libinput_get_device_handle(&pad.pad->base));
        for (auto const& tablet : m_tablets) {
            if (wlr_input_device_is_libinput(tablet->device) && libinput_device_get_device_group(wlr_libinput_get_device_handle(tablet->device)) == group)
                return tablet.get();
        }
    }
    return m_tablets.empty() ? nullptr : m_tablets.front().get();
}

void Tablets::KeyboardFocusChanged(wlr_surface* surface)
{
    for (auto const& pad : m_pads) {
        if (pad->entered == surface)
            continue;
        if (auto* before = std::exchange(pad->entered, nullptr))
            wlr_tablet_v2_tablet_pad_notify_leave(pad->forPrograms, before);
        auto* tablet = TabletOf(*pad);
        if (!surface || !tablet || !wlr_surface_accepts_tablet_v2(surface, tablet->tablet))
            continue;
        wlr_tablet_v2_tablet_pad_notify_enter(pad->forPrograms, tablet->tablet, surface);
        pad->entered = surface;
    }
}

// A tablet with a screen of its own belongs to that, which one knows by its size. Any
// other reaches all screens, as in Windows, and drivers count on that.
wlr_box Tablets::ReachOf(wlr_tablet const& tablet) const
{
    auto const isLike = [](double one, double other) { return one > 0 && other > 0 && std::abs(one - other) < other * 0.04; };
    wlr_output* own = nullptr;
    for (auto const& output : m_server.Outputs()) {
        auto* handle = output->Handle();
        if (handle->enabled && (m_pen.screen.empty() ? isLike(tablet.width_mm, handle->phys_width) && isLike(tablet.height_mm, handle->phys_height) : m_pen.screen == handle->name))
            own = handle;
    }
    wlr_box box {};
    wlr_output_layout_get_box(m_server.OutputLayout(), own, &box);
    if (box.width <= 0 || box.height <= 0)
        wlr_output_layout_get_box(m_server.OutputLayout(), nullptr, &box);
    return box;
}

bool Tablets::Place(Tool& tool, wlr_tablet_tool_axis_event const& event, double& x, double& y) const
{
    auto const* cursor = m_input.m_cursor;
    x = cursor->x;
    y = cursor->y;
    // Only what changed is told.
    bool const hasX = event.updated_axes & WLR_TABLET_TOOL_AXIS_X;
    bool const hasY = event.updated_axes & WLR_TABLET_TOOL_AXIS_Y;
    if (m_pen.isMouse || event.tool->type == WLR_TABLET_TOOL_TYPE_MOUSE || event.tool->type == WLR_TABLET_TOOL_TYPE_LENS) {
        // Not from where the pen was before it was lifted
        double const speed = (m_pen.isMouse ? std::pow(2.0, (m_pen.mouseSpeed - 5) / 2.5) : 1.0) * (m_pen.isLeftHanded ? -1 : 1);
        if (!std::exchange(tool.isNew, false)) {
            x += hasX ? event.dx * speed : 0;
            y += hasY ? event.dy * speed : 0;
        }
        return false;
    }
    tool.isNew = false;
    tool.x = hasX ? event.x : tool.x;
    tool.y = hasY ? event.y : tool.y;
    auto const reach = ReachOf(*event.tablet);
    double const left = m_pen.left / 100.0;
    double const top = m_pen.top / 100.0;
    double width = (m_pen.right - m_pen.left) / 100.0;
    double height = (m_pen.bottom - m_pen.top) / 100.0;
    if (auto const& tablet = *event.tablet; m_pen.keepsProportions && tablet.width_mm > 0 && tablet.height_mm > 0) {
        double const wanted = double(reach.width) / reach.height;
        double const now = width * tablet.width_mm / (height * tablet.height_mm);
        if (now > wanted)
            width *= wanted / now;
        else
            height *= now / wanted;
    }
    double const onX = m_pen.isLeftHanded ? 1 - tool.x : tool.x;
    double const onY = m_pen.isLeftHanded ? 1 - tool.y : tool.y;
    x = reach.x + std::clamp((onX - left) / width, 0.0, 1.0) * reach.width;
    y = reach.y + std::clamp((onY - top) / height, 0.0, 1.0) * reach.height;
    return true;
}

Tablets::Tool* Tablets::Active() const
{
    // The surface may have gone away meanwhile.
    auto const it = std::ranges::find_if(m_tools, [](auto const& tool) { return tool->isInProgram && tool->forPrograms->focused_surface; });
    return it == m_tools.end() ? nullptr : it->get();
}

Tablets::Tablet* Tablets::Find(wlr_tablet const* wanted) const
{
    auto const it = std::ranges::find_if(m_tablets, [&](auto const& tablet) { return tablet->device == &wanted->base; });
    return it == m_tablets.end() ? nullptr : it->get();
}

Tablets::Tool& Tablets::Find(wlr_tablet_tool* wanted)
{
    if (auto const it = std::ranges::find_if(m_tools, [&](auto const& tool) { return tool->tool == wanted; }); it != m_tools.end())
        return **it;
    auto& tool = *m_tools.emplace_back(std::make_unique<Tool>());
    tool.tool = wanted;
    tool.forPrograms = wlr_tablet_tool_create(m_manager, m_input.m_seat, wanted);
    tool.setCursor.Connect(tool.forPrograms->events.set_cursor, [this, &tool](void* data) {
        auto const* event = static_cast<wlr_tablet_v2_event_cursor*>(data);
        if (Active() != &tool || !OwnsCursor(event->seat_client))
            return;
        m_input.m_cursorName.clear();
        m_input.m_textCursor.Hide();
        wlr_cursor_set_surface(m_input.m_cursor, event->surface, event->hotspot_x, event->hotspot_y);
    });
    tool.destroy.Connect(wanted->events.destroy, [this, &tool](void*) {
        auto const held = std::exchange(tool.asMouse, {});
        for (auto const button : held)
            MouseButton(tool, button, false, Now());
        if (m_waiting.tool == &tool)
            m_waiting = {};
        if (m_near == &tool)
            m_near = nullptr;
        std::erase_if(m_tools, [&](auto const& other) { return other.get() == &tool; });
    });
    return tool;
}

bool Tablets::OwnsCursor(wlr_seat_client const* client) const
{
    auto const* tool = Active();
    return tool && client && wl_resource_get_client(tool->forPrograms->focused_surface->resource) == client->client;
}

bool Tablets::IsDownIn(Toplevel const& toplevel) const
{
    auto const* tool = Active();
    return tool && tool->isDown && wlr_surface_get_root_surface(tool->forPrograms->focused_surface) == toplevel.Surface();
}

bool Tablets::IsDownIn(wlr_seat_client const* client) const
{
    auto const* tool = Active();
    return tool && tool->isDown && OwnsCursor(client);
}

wlr_surface* Tablets::ProgramAt(Tablet const& tablet, Tool const& tool, double x, double y, double& surfaceX, double& surfaceY) const
{
    auto* seat = m_input.m_seat;
    // What the mouse does here, only the mouse can: windows that are moved, menus,
    // dragging, and whatever a click outside of it closes.
    if (!tool.asMouse.empty() || tool.isScrolling || m_waiting.tool == &tool || (IsEraser(tool) && !m_pen.eraserErases) || m_input.m_grab != Input::Grab::None || seat->drag || wlr_seat_pointer_has_grab(seat) || m_server.IsCycling() || m_server.Lock().IsLocked())
        return nullptr;
    if (auto* keyboard = wlr_seat_get_keyboard(seat); keyboard && (wlr_keyboard_get_modifiers(keyboard) & WLR_MODIFIER_LOGO))
        return nullptr;
    auto const target = m_input.TargetAt(x, y);
    if (!target.surface || dynamic_cast<LayerSurface*>(target.owner) || !wlr_surface_accepts_tablet_v2(target.surface, tablet.tablet))
        return nullptr;
    // Ours do nothing with a pen, except for showing how hard it is pressed. As a mouse,
    // it also has tooltips and the like there.
    if (ShellProtocol::IsOwnProgram(wl_resource_get_client(target.surface->resource), "TabletSettings"))
        return nullptr;
    surfaceX = target.x;
    surfaceY = target.y;
    return target.surface;
}

void Tablets::Moved(wlr_tablet_tool_axis_event const& event)
{
    m_server.NotifyActivity();
    auto* tablet = Find(event.tablet);
    if (!tablet)
        return;
    auto& tool = Find(event.tool);
    auto* cursor = m_input.m_cursor;
    double x = 0;
    double y = 0;
    bool const isAbsolute = Place(tool, event, x, y);
    // The second tap of two may be a little beside the first one.
    if (isAbsolute && tool.taps == 1 && !tool.isDown && tool.asMouse.empty() && !m_waiting.tool && event.time_msec - tool.tapTime <= m_input.m_doubleClickTime
        && std::hypot(x - tool.tapX, y - tool.tapY) <= m_pen.DoubleTapPixels()) {
        x = tool.tapX;
        y = tool.tapY;
    }
    if (tool.isScrolling) {
        // The page follows the pen.
        Scroll(tool, cursor->y - y, event.time_msec);
        wlr_cursor_warp_closest(cursor, nullptr, x, y);
        return;
    }
    if (m_waiting.tool == &tool) {
        m_waiting.path += std::hypot(x - m_waiting.lastX, y - m_waiting.lastY);
        m_waiting.lastX = x;
        m_waiting.lastY = y;
        if (!GoesOnWaiting(event.time_msec))
            StopWaiting();
    }

    // As with a mouse, whoever has it while it is down keeps it.
    bool const isHeld = Active() == &tool && (tool.isDown || !tool.buttons.empty());
    double surfaceX = 0;
    double surfaceY = 0;
    auto* surface = isHeld ? tool.forPrograms->focused_surface : ProgramAt(*tablet, tool, x, y, surfaceX, surfaceY);
    if (!surface) {
        Leave(tool);
        ShowCursor(true, tool);
        if (isAbsolute)
            m_input.MoveTo(x, y, event.time_msec);
        else
            m_input.MoveBy(tablet->device, x - cursor->x, y - cursor->y, event.time_msec);
        if ((event.updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL) && event.wheel_delta != 0)
            Scroll(tool, event.wheel_delta, event.time_msec);
        wlr_seat_pointer_notify_frame(m_input.m_seat);
        return;
    }

    if (isAbsolute)
        wlr_cursor_warp_closest(cursor, nullptr, x, y);
    else
        wlr_cursor_move(cursor, tablet->device, x - cursor->x, y - cursor->y);
    if (!isHeld) {
        if (Active() != &tool) {
            MouseMoved(); // another pen
            m_input.HoverFrame(nullptr, {});
            wlr_seat_pointer_notify_clear_focus(m_input.m_seat);
            wlr_seat_pointer_notify_frame(m_input.m_seat);
            m_near = nullptr;
            m_input.m_cursorName.clear();
            m_input.SetCursor("default"); // until the program says something else
        }
        tool.originX = x - surfaceX;
        tool.originY = y - surfaceY;
        wlr_tablet_v2_tablet_tool_notify_proximity_in(tool.forPrograms, tablet->tablet, surface);
        tool.isInProgram = true;
    }
    wlr_tablet_v2_tablet_tool_notify_motion(tool.forPrograms, cursor->x - tool.originX, cursor->y - tool.originY);
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE)
        wlr_tablet_v2_tablet_tool_notify_pressure(tool.forPrograms, PenSettings::Pressure(event.pressure, IsEraser(tool) ? m_pen.eraserFeel : m_pen.tipFeel));
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE)
        wlr_tablet_v2_tablet_tool_notify_distance(tool.forPrograms, event.distance);
    if (event.updated_axes & (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y)) {
        if (event.updated_axes & WLR_TABLET_TOOL_AXIS_TILT_X)
            tool.tiltX = event.tilt_x;
        if (event.updated_axes & WLR_TABLET_TOOL_AXIS_TILT_Y)
            tool.tiltY = event.tilt_y;
        double const more = 1 + m_pen.tilt * 0.35;
        wlr_tablet_v2_tablet_tool_notify_tilt(tool.forPrograms, std::clamp(tool.tiltX * more, -80.0, 80.0), std::clamp(tool.tiltY * more, -80.0, 80.0));
    }
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_ROTATION)
        wlr_tablet_v2_tablet_tool_notify_rotation(tool.forPrograms, event.rotation);
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_SLIDER)
        wlr_tablet_v2_tablet_tool_notify_slider(tool.forPrograms, event.slider);
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL)
        wlr_tablet_v2_tablet_tool_notify_wheel(tool.forPrograms, event.wheel_delta, 0);
    m_input.m_textCursor.Update();
}

void Tablets::Near(wlr_tablet_tool_proximity_event const& event)
{
    m_server.NotifyActivity();
    auto& tool = Find(event.tool);
    if (event.state == WLR_TABLET_TOOL_PROXIMITY_IN) {
        tool.isNew = true; // where it is follows right after this
        return;
    }
    if (m_waiting.tool == &tool)
        ReleaseWaiting(tool, event.time_msec);
    auto const actions = tool.held;
    for (auto const& [button, action] : actions)
        Act(tool, button, false, event.time_msec);
    auto const held = tool.asMouse;
    for (auto const button : held)
        MouseButton(tool, button, false, event.time_msec);
    if (tool.isInProgram) {
        Leave(tool);
        m_input.Refresh();
    }
    ShowCursor(false, tool);
}

// The same that a click does
void Tablets::PressedIn(Tool const& tool) const
{
    m_input.m_superAlone = false;
    if (auto* toplevel = m_server.ToplevelFor(tool.forPrograms->focused_surface)) {
        m_server.Focus(toplevel);
        toplevel->Touched();
    }
}

void Tablets::Tapped(Tool& tool, std::uint32_t time)
{
    auto const* cursor = m_input.m_cursor;
    bool const isSecond = tool.taps == 1 && time - tool.tapTime <= m_input.m_doubleClickTime && std::hypot(cursor->x - tool.tapX, cursor->y - tool.tapY) <= std::max(4, m_pen.DoubleTapPixels());
    tool.taps = isSecond ? 2 : 1;
    tool.tapTime = time;
    tool.tapX = cursor->x;
    tool.tapY = cursor->y;
    if (isSecond ? m_pen.showsDoubleTap : m_pen.showsTap)
        m_rings.Show(isSecond ? PenRings::Kind::DoubleTap : PenRings::Kind::Tap, cursor->x, cursor->y);
    if (m_pen.clickSound)
        Sound::Play("Navigating");
}

void Tablets::Tip(wlr_tablet_tool_tip_event const& event)
{
    m_server.NotifyActivity();
    auto& tool = Find(event.tool);
    bool const isDown = event.state == WLR_TABLET_TOOL_TIP_DOWN;
    if (Active() == &tool) {
        if (std::exchange(tool.isDown, isDown) == isDown)
            return;
        if (isDown) {
            tool.taps = tool.taps == 1 ? 1 : 0;
            wlr_tablet_v2_tablet_tool_notify_down(tool.forPrograms);
            PressedIn(tool);
        } else {
            wlr_tablet_v2_tablet_tool_notify_up(tool.forPrograms);
        }
        // Without a ring, as the pen may be drawing there
        if (isDown) {
            tool.tapTime = event.time_msec;
            tool.tapX = m_input.m_cursor->x;
            tool.tapY = m_input.m_cursor->y;
            tool.taps = tool.taps == 1 ? 2 : 1;
        }
        return;
    }
    if (isDown) {
        // With a button of the pen, it only is that button.
        if (!tool.asMouse.empty()) {
            if (m_pen.showsButtonTap)
                m_rings.Show(PenRings::Kind::ButtonTap, m_input.m_cursor->x, m_input.m_cursor->y);
            return;
        }
        if ((m_pen.holdForRightClick || m_pen.usesFlicks) && !m_input.m_constraint && !tool.isScrolling) {
            BeginToWait(tool, event.time_msec);
            return;
        }
        Tapped(tool, event.time_msec);
    } else if (m_waiting.tool == &tool) {
        ReleaseWaiting(tool, event.time_msec);
        return;
    }
    MouseButton(tool, BTN_LEFT, isDown, event.time_msec);
}

static constexpr double s_still = 4; // pixels that a pen moves even if it is held still

void Tablets::BeginToWait(Tool& tool, std::uint32_t time)
{
    auto const* cursor = m_input.m_cursor;
    m_waiting = { .tool = &tool, .time = time, .x = cursor->x, .y = cursor->y, .path = 0, .lastX = cursor->x, .lastY = cursor->y, .isRight = false };
    if (!m_pen.holdForRightClick)
        return;
    wl_event_source_timer_update(m_holdTimer, m_pen.HoldTime());
    m_rings.Show(PenRings::Kind::Hold, cursor->x, cursor->y, m_pen.HoldTime());
}

// How long a flick may take. Windows wants some 10 millimeters, quickly and straight.
static std::uint32_t FlickTime(PenSettings const& pen) { return std::uint32_t(400 - pen.flickPrecision * 50); }

bool Tablets::GoesOnWaiting(std::uint32_t time) const
{
    if (std::hypot(m_waiting.lastX - m_waiting.x, m_waiting.lastY - m_waiting.y) <= s_still)
        return true;
    return m_pen.usesFlicks && !m_waiting.isRight && time - m_waiting.time <= FlickTime(m_pen);
}

int Tablets::FlickDirection(std::uint32_t time) const
{
    double const dx = m_waiting.lastX - m_waiting.x;
    double const dy = m_waiting.lastY - m_waiting.y;
    double const length = std::hypot(dx, dy);
    if (!m_pen.usesFlicks || m_waiting.isRight || time - m_waiting.time > FlickTime(m_pen) || length < 24 + m_pen.flickPrecision * 6 || length < m_waiting.path * (0.8 + m_pen.flickPrecision * 0.03))
        return -1;
    // Clockwise from above, in eighths
    double const turn = std::atan2(dx, -dy) / (std::numbers::pi / 4);
    int const direction = int(std::lround(turn) + 8) % 8;
    // Not halfway between two of them, and slanted only if that is wanted
    if (std::abs(turn - std::lround(turn)) > 0.45 || (direction % 2 == 1 && !m_pen.editsWithFlicks))
        return -1;
    return m_pen.flicks[std::size_t(direction)] == PenSettings::Flick::Nothing ? -1 : direction;
}

// The click begins where the pen came down.
void Tablets::StopWaiting()
{
    auto const waiting = std::exchange(m_waiting, {});
    wl_event_source_timer_update(m_holdTimer, 0);
    m_rings.EndHold();
    if (!waiting.tool)
        return;
    m_input.MoveTo(waiting.x, waiting.y, waiting.time);
    Tapped(*waiting.tool, waiting.time);
    MouseButton(*waiting.tool, BTN_LEFT, true, waiting.time);
}

void Tablets::ReleaseWaiting(Tool& tool, std::uint32_t time)
{
    int const direction = FlickDirection(time);
    if (direction < 0 && !m_waiting.isRight) {
        auto const [x, y] = std::pair { m_waiting.lastX, m_waiting.lastY };
        StopWaiting();
        if (std::hypot(x - tool.tapX, y - tool.tapY) > s_still) {
            m_input.MoveTo(x, y, time);
            wlr_seat_pointer_notify_frame(m_input.m_seat);
        }
        MouseButton(tool, BTN_LEFT, false, time);
        return;
    }
    auto const waiting = std::exchange(m_waiting, {});
    wl_event_source_timer_update(m_holdTimer, 0);
    m_rings.EndHold();
    m_input.MoveTo(waiting.x, waiting.y, time);
    if (direction >= 0) {
        Do(m_pen.flicks[std::size_t(direction)]);
        return;
    }
    if (m_pen.showsButtonTap)
        m_rings.Show(PenRings::Kind::ButtonTap, waiting.x, waiting.y);
    MouseButton(tool, BTN_RIGHT, true, time);
    MouseButton(tool, BTN_RIGHT, false, time);
}

void Tablets::Do(PenSettings::Flick flick)
{
    using enum PenSettings::Flick;
    static constexpr double page = 15 * 9; // nine notches of a wheel
    auto const scroll = [&](double by) {
        wlr_seat_pointer_notify_axis(m_input.m_seat, Now(), WL_POINTER_AXIS_VERTICAL_SCROLL, by, int(by / 15 * WLR_POINTER_AXIS_DISCRETE_STEP), WL_POINTER_AXIS_SOURCE_WHEEL, WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
        wlr_seat_pointer_notify_frame(m_input.m_seat);
    };
    switch (flick) {
    case Nothing:
        break;
    case ScrollUp:
        scroll(-page);
        break;
    case ScrollDown:
        scroll(page);
        break;
    case Back:
        m_input.TypeShortcut(WLR_MODIFIER_ALT, XKB_KEY_Left);
        break;
    case Forward:
        m_input.TypeShortcut(WLR_MODIFIER_ALT, XKB_KEY_Right);
        break;
    case Cut:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_x);
        break;
    case Copy:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_c);
        break;
    case Paste:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_v);
        break;
    case Delete:
        m_input.TypeShortcut(0, XKB_KEY_Delete);
        break;
    case Undo:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_z);
        break;
    case Redo:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_y);
        break;
    case Save:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_s);
        break;
    case Print:
        m_input.TypeShortcut(WLR_MODIFIER_CTRL, XKB_KEY_p);
        break;
    }
}

void Tablets::Button(wlr_tablet_tool_button_event const& event)
{
    m_server.NotifyActivity();
    auto& tool = Find(event.tool);
    Act(tool, event.button, event.state == WLR_BUTTON_PRESSED, event.time_msec);
}

void Tablets::Act(Tool& tool, std::uint32_t button, bool down, std::uint32_t time)
{
    using enum PenSettings::Button;
    // Those of a mouse, and a third one of a pen, are what they are.
    bool const isOfPen = button == BTN_STYLUS || button == BTN_STYLUS2;
    auto action = button == BTN_STYLUS2 ? m_pen.upper : m_pen.lower;
    if (isOfPen && down) {
        tool.held[button] = action;
    } else if (isOfPen) {
        auto const it = tool.held.find(button);
        if (it == tool.held.end())
            return;
        action = it->second;
        tool.held.erase(it);
    }
    // For a program that knows pens, the right and the middle click are the two buttons.
    if (auto const known = !isOfPen ? button : action == RightClick ? BTN_STYLUS : action == MiddleClick ? BTN_STYLUS2 : 0; Active() == &tool && known) {
        if (down ? !tool.buttons.insert(known).second : tool.buttons.erase(known) == 0)
            return;
        wlr_tablet_v2_tablet_tool_notify_button(tool.forPrograms, known, down ? ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED : ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED);
        if (down)
            PressedIn(tool);
        return;
    }
    if (isOfPen && action == Nothing)
        return;
    if (Active() == &tool) {
        // The rest is what a mouse does.
        Leave(tool);
        m_input.Refresh();
    }
    if (down && m_waiting.tool == &tool) {
        // The tip came down first: it is the button now, and no click.
        m_waiting = {};
        wl_event_source_timer_update(m_holdTimer, 0);
        m_rings.EndHold();
    }
    if (down && isOfPen && m_pen.showsButton)
        m_rings.Show(PenRings::Kind::Button, m_input.m_cursor->x, m_input.m_cursor->y);
    if (!isOfPen) {
        MouseButton(tool, button == BTN_STYLUS3 ? BTN_SIDE : button, down, time);
        return;
    }
    switch (action) {
    case RightClick:
        MouseButton(tool, BTN_RIGHT, down, time);
        break;
    case MiddleClick:
        MouseButton(tool, BTN_MIDDLE, down, time);
        break;
    case LeftClick:
        MouseButton(tool, BTN_LEFT, down, time);
        break;
    case Back:
        MouseButton(tool, BTN_SIDE, down, time);
        break;
    case Forward:
        MouseButton(tool, BTN_EXTRA, down, time);
        break;
    case DoubleClick:
        for (int i = 0; down && i < 2; ++i) {
            MouseButton(tool, BTN_LEFT, true, time);
            MouseButton(tool, BTN_LEFT, false, time);
        }
        break;
    case PenSettings::Button::Scroll:
        tool.isScrolling = down;
        tool.scrolled = 0;
        break;
    case Nothing:
        break;
    }
}

void Tablets::Scroll(Tool& tool, double by, std::uint32_t time)
{
    // Programs that only know the notches of a wheel get them as they become full.
    tool.scrolled += by / 15 * WLR_POINTER_AXIS_DISCRETE_STEP;
    int const steps = int(tool.scrolled);
    tool.scrolled -= steps;
    if (by == 0)
        return;
    wlr_seat_pointer_notify_axis(m_input.m_seat, time, WL_POINTER_AXIS_VERTICAL_SCROLL, by, steps, WL_POINTER_AXIS_SOURCE_WHEEL, WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
    wlr_seat_pointer_notify_frame(m_input.m_seat);
}

bool Tablets::HasCursor() const { return m_near && m_pen.hasPenCursor; }

// A star of 9x9 pixels, as in a picture of the original
void Tablets::DrawCursor() const
{
    if (IsEraser(*m_near) && wlr_xcursor_manager_get_xcursor(m_input.m_cursorTheme, "vitre32-eraser", 1)) {
        wlr_cursor_set_xcursor(m_input.m_cursor, m_input.m_cursorTheme, "vitre32-eraser");
        return;
    }
    static constexpr int size = 9;
    static constexpr char const* star[size] = {
        "    g    ",
        "    b    ",
        "   blb   ",
        "  blwlb  ",
        "gblwwwlbg",
        "  blwlb  ",
        "   blb   ",
        "    b    ",
        "    g    ",
    };
    auto* buffer = CreatePixels(size, size, [](std::uint32_t* pixels) {
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                char const c = star[y][x];
                pixels[y * size + x] = c == 'b' ? 0xff000000 : c == 'g' ? 0x80000000 : c == 'l' ? 0xffa4a4a4 : c == 'w' ? 0xffffffff : 0;
            }
        }
    });
    wlr_cursor_set_buffer(m_input.m_cursor, buffer, size / 2, size / 2, 1);
    wlr_buffer_drop(buffer);
}

void Tablets::ShowCursor(bool isNear, Tool const& tool)
{
    auto const it = std::ranges::find_if(m_tools, [&](auto const& other) { return other.get() == &tool; });
    auto* now = isNear && it != m_tools.end() ? it->get() : nullptr;
    if (m_near == now || (!isNear && m_near != &tool))
        return;
    m_near = now;
    if (HasCursor()) {
        m_input.m_cursorName.clear();
        m_input.ShowCursor("default");
    } else if (!now) {
        // Whoever is below the pointer says anew what it looks like.
        m_input.m_cursorName.clear();
        wlr_seat_pointer_notify_clear_focus(m_input.m_seat);
        m_input.Refresh();
        if (!m_input.m_seat->pointer_state.focused_surface)
            return;
        m_input.ShowCursor("default");
    }
}

// Not swapped for left-handed people, and without ClickLock: both are for the mouse.
void Tablets::MouseButton(Tool& tool, std::uint32_t button, bool down, std::uint32_t time)
{
    if (down ? !tool.asMouse.insert(button).second : tool.asMouse.erase(button) == 0)
        return;
    wlr_pointer_button_event event {};
    event.time_msec = time;
    event.button = button;
    event.state = down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED;
    if (down)
        m_input.Pressed(event);
    else
        m_input.Released(event);
    wlr_seat_pointer_notify_frame(m_input.m_seat);
}

void Tablets::Leave(Tool& tool)
{
    if (tool.forPrograms->focused_surface) {
        for (auto const button : tool.buttons)
            wlr_tablet_v2_tablet_tool_notify_button(tool.forPrograms, button, ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED);
        if (tool.isDown)
            wlr_tablet_v2_tablet_tool_notify_up(tool.forPrograms);
        wlr_tablet_v2_tablet_tool_notify_proximity_out(tool.forPrograms);
    }
    tool.buttons.clear();
    tool.isDown = false;
    tool.isInProgram = false;
}

void Tablets::HandOver(bool holdsButton)
{
    auto* tool = Active();
    if (!tool)
        return;
    Leave(*tool);
    tool->asMouse.insert(BTN_LEFT);
    if (!holdsButton)
        return;
    // The seat has to know of the button, but nobody else.
    wlr_seat_pointer_notify_clear_focus(m_input.m_seat);
    wlr_seat_pointer_notify_button(m_input.m_seat, Now(), BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
}

void Tablets::MouseMoved()
{
    if (m_near && m_near->asMouse.empty() && m_waiting.tool != m_near)
        ShowCursor(false, *m_near);
    if (auto* tool = Active(); tool && !tool->isDown && tool->buttons.empty())
        Leave(*tool);
}

void Tablets::Cancel()
{
    m_waiting = {};
    wl_event_source_timer_update(m_holdTimer, 0);
    m_rings.EndHold();
    for (auto const& tool : m_tools) {
        Leave(*tool);
        tool->asMouse.clear();
        tool->held.clear();
        tool->isScrolling = false;
    }
}

}
