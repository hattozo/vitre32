// SPDX-License-Identifier: BSD-2-Clause
#include "Tablets.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Output.h"
#include "SessionLock.h"
#include "ShellProtocol.h"
#include "Toplevel.h"

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <utility>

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
    , m_manager(wlr_tablet_v2_create(server.Display()))
{
    auto& events = input.m_cursor->events;
    m_axis.Connect(events.tablet_tool_axis, [this](void* data) { Moved(*static_cast<wlr_tablet_tool_axis_event*>(data)); });
    m_proximity.Connect(events.tablet_tool_proximity, [this](void* data) { Near(*static_cast<wlr_tablet_tool_proximity_event*>(data)); });
    m_tip.Connect(events.tablet_tool_tip, [this](void* data) { Tip(*static_cast<wlr_tablet_tool_tip_event*>(data)); });
    m_button.Connect(events.tablet_tool_button, [this](void* data) { Button(*static_cast<wlr_tablet_tool_button_event*>(data)); });
}

Tablets::~Tablets() = default;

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
    Map(device);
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
void Tablets::Map(wlr_input_device* device) const
{
    auto const* tablet = wlr_tablet_from_input_device(device);
    auto const isLike = [](double one, double other) { return one > 0 && other > 0 && std::abs(one - other) < other * 0.04; };
    wlr_output* own = nullptr;
    for (auto const& output : m_server.Outputs()) {
        auto* handle = output->Handle();
        if (handle->enabled && isLike(tablet->width_mm, handle->phys_width) && isLike(tablet->height_mm, handle->phys_height))
            own = handle;
    }
    wlr_cursor_map_input_to_output(m_input.m_cursor, device, own);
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
    if (!tool.asMouse.empty() || m_input.m_grab != Input::Grab::None || seat->drag || wlr_seat_pointer_has_grab(seat) || m_server.IsCycling() || m_server.Lock().IsLocked())
        return nullptr;
    if (auto* keyboard = wlr_seat_get_keyboard(seat); keyboard && (wlr_keyboard_get_modifiers(keyboard) & WLR_MODIFIER_LOGO))
        return nullptr;
    auto const target = m_input.TargetAt(x, y);
    if (!target.surface || dynamic_cast<LayerSurface*>(target.owner) || !wlr_surface_accepts_tablet_v2(target.surface, tablet.tablet))
        return nullptr;
    // Ours do nothing with a pen. As a mouse, it also has tooltips and the like there.
    if (ShellProtocol::IsOwnProgram(wl_resource_get_client(target.surface->resource)))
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
    double x = cursor->x;
    double y = cursor->y;
    bool const isMouse = event.tool->type == WLR_TABLET_TOOL_TYPE_MOUSE || event.tool->type == WLR_TABLET_TOOL_TYPE_LENS;
    // Only what changed is told.
    double const atX = event.updated_axes & WLR_TABLET_TOOL_AXIS_X ? event.x : NAN;
    double const atY = event.updated_axes & WLR_TABLET_TOOL_AXIS_Y ? event.y : NAN;
    if (isMouse) {
        x += event.updated_axes & WLR_TABLET_TOOL_AXIS_X ? event.dx : 0;
        y += event.updated_axes & WLR_TABLET_TOOL_AXIS_Y ? event.dy : 0;
    } else {
        wlr_cursor_absolute_to_layout_coords(cursor, tablet->device, atX, atY, &x, &y);
    }

    // As with a mouse, whoever has it while it is down keeps it.
    bool const isHeld = Active() == &tool && (tool.isDown || !tool.buttons.empty());
    double surfaceX = 0;
    double surfaceY = 0;
    auto* surface = isHeld ? tool.forPrograms->focused_surface : ProgramAt(*tablet, tool, x, y, surfaceX, surfaceY);
    if (!surface) {
        Leave(tool);
        if (isMouse)
            m_input.MoveBy(tablet->device, x - cursor->x, y - cursor->y, event.time_msec);
        else
            m_input.MoveToAbsolute(tablet->device, atX, atY, event.time_msec);
        if ((event.updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL) && event.wheel_delta != 0)
            wlr_seat_pointer_notify_axis(m_input.m_seat, event.time_msec, WL_POINTER_AXIS_VERTICAL_SCROLL, event.wheel_delta,
                int(event.wheel_delta / 15 * WLR_POINTER_AXIS_DISCRETE_STEP), WL_POINTER_AXIS_SOURCE_WHEEL, WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
        wlr_seat_pointer_notify_frame(m_input.m_seat);
        return;
    }

    if (isMouse)
        wlr_cursor_move(cursor, tablet->device, x - cursor->x, y - cursor->y);
    else
        wlr_cursor_warp_absolute(cursor, tablet->device, atX, atY);
    if (!isHeld) {
        if (Active() != &tool) {
            MouseMoved(); // another pen
            m_input.HoverFrame(nullptr, {});
            wlr_seat_pointer_notify_clear_focus(m_input.m_seat);
            wlr_seat_pointer_notify_frame(m_input.m_seat);
            m_input.SetCursor("default"); // until the program says something else
        }
        tool.originX = x - surfaceX;
        tool.originY = y - surfaceY;
        wlr_tablet_v2_tablet_tool_notify_proximity_in(tool.forPrograms, tablet->tablet, surface);
        tool.isInProgram = true;
    }
    wlr_tablet_v2_tablet_tool_notify_motion(tool.forPrograms, cursor->x - tool.originX, cursor->y - tool.originY);
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE)
        wlr_tablet_v2_tablet_tool_notify_pressure(tool.forPrograms, event.pressure);
    if (event.updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE)
        wlr_tablet_v2_tablet_tool_notify_distance(tool.forPrograms, event.distance);
    if (event.updated_axes & (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y)) {
        if (event.updated_axes & WLR_TABLET_TOOL_AXIS_TILT_X)
            tool.tiltX = event.tilt_x;
        if (event.updated_axes & WLR_TABLET_TOOL_AXIS_TILT_Y)
            tool.tiltY = event.tilt_y;
        wlr_tablet_v2_tablet_tool_notify_tilt(tool.forPrograms, tool.tiltX, tool.tiltY);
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
    if (event.state == WLR_TABLET_TOOL_PROXIMITY_IN) {
        // The screens may have changed. Where the pen is follows right after this.
        if (auto const* tablet = Find(event.tablet))
            Map(tablet->device);
        return;
    }
    auto& tool = Find(event.tool);
    auto const held = tool.asMouse;
    for (auto const button : held)
        MouseButton(tool, button, false, event.time_msec);
    if (tool.isInProgram) {
        Leave(tool);
        m_input.Refresh();
    }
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

void Tablets::Tip(wlr_tablet_tool_tip_event const& event)
{
    m_server.NotifyActivity();
    auto& tool = Find(event.tool);
    bool const isDown = event.state == WLR_TABLET_TOOL_TIP_DOWN;
    if (Active() == &tool) {
        if (std::exchange(tool.isDown, isDown) == isDown)
            return;
        if (isDown) {
            wlr_tablet_v2_tablet_tool_notify_down(tool.forPrograms);
            PressedIn(tool);
        } else {
            wlr_tablet_v2_tablet_tool_notify_up(tool.forPrograms);
        }
        return;
    }
    MouseButton(tool, BTN_LEFT, isDown, event.time_msec);
}

void Tablets::Button(wlr_tablet_tool_button_event const& event)
{
    m_server.NotifyActivity();
    auto& tool = Find(event.tool);
    bool const isDown = event.state == WLR_BUTTON_PRESSED;
    if (Active() == &tool) {
        if (isDown ? !tool.buttons.insert(event.button).second : tool.buttons.erase(event.button) == 0)
            return;
        wlr_tablet_v2_tablet_tool_notify_button(tool.forPrograms, event.button, zwp_tablet_pad_v2_button_state(event.state));
        if (isDown)
            PressedIn(tool);
        return;
    }
    auto const button = event.button == BTN_STYLUS ? BTN_RIGHT : event.button == BTN_STYLUS2 ? BTN_MIDDLE : event.button == BTN_STYLUS3 ? BTN_SIDE : event.button;
    MouseButton(tool, button, isDown, event.time_msec);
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
    if (auto* tool = Active(); tool && !tool->isDown && tool->buttons.empty())
        Leave(*tool);
}

void Tablets::Cancel()
{
    for (auto const& tool : m_tools) {
        Leave(*tool);
        tool->asMouse.clear();
    }
}

}
