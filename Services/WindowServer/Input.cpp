// SPDX-License-Identifier: BSD-2-Clause
#include "Input.h"

#include "XConfinement.h"

#include "GlassSheet.h"
#include "LayerSurface.h"
#include "Output.h"
#include "PopupMenu.h"
#include "SessionLock.h"
#include "ShellProtocol.h"
#include "Toplevel.h"
#include "WindowMotion.h"

#include <utility>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <span>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace Vitre {

static constexpr int s_dragPollInterval = 30; // milliseconds

Input::Input(Server& server)
    : m_server(server)
    , m_seat(wlr_seat_create(server.Display(), "seat0"))
    , m_cursor(wlr_cursor_create())
    , m_textCursor(server, m_cursor)
    , m_cursorTheme(wlr_xcursor_manager_create(std::getenv("XCURSOR_THEME"), 24)) // set in Main.cpp
{
    m_tip = std::make_unique<ButtonTip>(server);
    m_securityTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        auto& self = *static_cast<Input*>(data);
        if (self.m_server.HasPanel() && !self.m_server.HasExclusiveLayer() && !self.m_server.Lock().IsLocked() && !self.m_server.IsEnding())
            self.m_server.RunOwn("SystemMonitor");
        return 0; }, this);
    m_volumeTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<Input*>(data)->RepeatVolume();
        return 0;
    }, this);
    m_cycleTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        static_cast<Input*>(data)->RepeatCycle();
        return 0; }, this);
    wlr_cursor_attach_output_layout(m_cursor, server.OutputLayout());

    m_newInput.Connect(server.Backend()->events.new_input, [this](void* data) { AddDevice(static_cast<wlr_input_device*>(data)); });
    m_motion.Connect(m_cursor->events.motion, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_motion_event*>(data);
        m_server.NotifyActivity();
        m_tablets->MouseMoved();
        m_absolute.reset();
        double dx = event->delta_x;
        double dy = event->delta_y;
        if (!Moved(*event, dx, dy))
            return;
        Confine(dx, dy);
        wlr_cursor_move(m_cursor, &event->pointer->base, dx, dy);
        Motion(event->time_msec);
        m_textCursor.Update();
    });
    m_motionAbsolute.Connect(m_cursor->events.motion_absolute, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
        m_server.NotifyActivity();
        m_tablets->MouseMoved();
        double x = 0;
        double y = 0;
        wlr_cursor_absolute_to_layout_coords(m_cursor, &event->pointer->base, event->x, event->y, &x, &y);
        MoveTo(x, y, event->time_msec);
    });
    m_button.Connect(m_cursor->events.button, [this](void* data) { ButtonEvent(*static_cast<wlr_pointer_button_event*>(data)); });
    m_axis.Connect(m_cursor->events.axis, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_axis_event*>(data);
        if (m_server.IsCycling()) {
            // The wheel turns through the windows, too.
            m_cycleTurns += event->delta_discrete;
            for (; std::abs(m_cycleTurns) >= WLR_POINTER_AXIS_DISCRETE_STEP; m_cycleTurns -= m_cycleTurns > 0 ? WLR_POINTER_AXIS_DISCRETE_STEP : -WLR_POINTER_AXIS_DISCRETE_STEP)
                m_server.CycleFocus(m_cycleTurns > 0 ? 1 : -1);
            return;
        }
        m_cycleTurns = 0;
        m_server.NotifyActivity();
        wlr_seat_pointer_notify_axis(m_seat, event->time_msec, event->orientation, event->delta,
            event->delta_discrete, event->source, event->relative_direction);
    });
    m_frame.Connect(m_cursor->events.frame, [this](void*) { wlr_seat_pointer_notify_frame(m_seat); });

    m_relativePointers = wlr_relative_pointer_manager_v1_create(server.Display());
    m_constraints = wlr_pointer_constraints_v1_create(server.Display());
    m_newConstraint.Connect(m_constraints->events.new_constraint, [this](void*) { UpdateConstraint(); });
    m_pointerFocus.Connect(m_seat->pointer_state.events.focus_change, [this](void*) { UpdateConstraint(); });
    m_keyboardFocus.Connect(m_seat->keyboard_state.events.focus_change, [this](void* data) {
        m_tablets->KeyboardFocusChanged(static_cast<wlr_seat_keyboard_focus_change_event*>(data)->new_surface);
        UpdateConstraint();
    });
    m_tablets = std::make_unique<Tablets>(server, *this);

    m_requestCursor.Connect(m_seat->events.request_set_cursor, [this](void* data) {
        auto const* event = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
        // Only the client under the pointer may, and not during a grab.
        if (m_grab != Grab::None || m_seat->drag || event->seat_client != m_seat->pointer_state.focused_client)
            return;
        if (m_tablets->HasCursor() && !m_tablets->IsInProgram())
            return;
        m_cursorName.clear();
        m_textCursor.Hide();
        wlr_cursor_set_surface(m_cursor, event->surface, event->hotspot_x, event->hotspot_y);
    });
    auto* shapes = wlr_cursor_shape_manager_v1_create(server.Display(), 1);
    m_requestCursorShape.Connect(shapes->events.request_set_shape, [this](void* data) {
        auto const* event = static_cast<wlr_cursor_shape_manager_v1_request_set_shape_event*>(data);
        bool const isPen = event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_TABLET_TOOL;
        if (m_grab != Grab::None || m_seat->drag || !(isPen ? m_tablets->OwnsCursor(event->seat_client) : event->seat_client == m_seat->pointer_state.focused_client))
            return;
        m_cursorName.clear();
        ShowCursor(wlr_cursor_shape_v1_name(event->shape));
    });

    m_requestSelection.Connect(m_seat->events.request_set_selection, [this](void* data) {
        auto const* event = static_cast<wlr_seat_request_set_selection_event*>(data);
        wlr_seat_set_selection(m_seat, event->source, event->serial);
    });
    m_requestPrimarySelection.Connect(m_seat->events.request_set_primary_selection, [this](void* data) {
        auto const* event = static_cast<wlr_seat_request_set_primary_selection_event*>(data);
        wlr_seat_set_primary_selection(m_seat, event->source, event->serial);
    });
    m_requestDrag.Connect(m_seat->events.request_start_drag, [this](void* data) {
        auto const* event = static_cast<wlr_seat_request_start_drag_event*>(data);
        if (wlr_seat_validate_pointer_grab_serial(m_seat, event->origin, event->serial))
            wlr_seat_start_pointer_drag(m_seat, event->drag, event->serial);
        else if (event->drag->seat_client && m_tablets->IsDownIn(event->drag->seat_client)) {
            m_tablets->HandOver(true);
            wlr_seat_start_pointer_drag(m_seat, event->drag, event->serial);
        } else
            wlr_data_source_destroy(event->drag->source);
    });
    // The program under the pointer answers whether it takes the data only after
    // the pointer moved, and wlroots doesn't tell when it does.
    m_dragTimer = wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        auto* self = static_cast<Input*>(data);
        if (self->m_seat->drag) {
            self->UpdateDragCursor();
            wl_event_source_timer_update(self->m_dragTimer, s_dragPollInterval);
        }
        return 0; }, this);
    m_startDrag.Connect(m_seat->events.start_drag, [this](void* data) {
        auto* drag = static_cast<wlr_drag*>(data);
        auto* tree = m_server.LayerTree(Layer::DragIcon);
        if (drag->icon)
            wlr_scene_drag_icon_create(tree, drag->icon);
        wlr_scene_node_set_position(&tree->node, int(m_cursor->x), int(m_cursor->y));
        UpdateDragCursor();
        wl_event_source_timer_update(m_dragTimer, s_dragPollInterval);
        m_dragDestroy.Connect(drag->events.destroy, [this](void*) {
            m_dragDestroy.Disconnect();
            wl_event_source_timer_update(m_dragTimer, 0);
            Refresh();
        });
    });

    m_keyboardGrabEnd.Connect(m_seat->events.keyboard_grab_end, [this](void*) { m_server.PopupGrabEnded(); });

    // Always both: programs handle a keyboard that comes and goes badly. They
    // also expect to learn its layout, and Electron crashes otherwise.
    static constexpr wlr_keyboard_impl none { .name = "none", .led_update = nullptr };
    wlr_keyboard_init(&m_noKeyboard, &none, "none");
    ApplyLayout(&m_noKeyboard);
    wlr_seat_set_keyboard(m_seat, &m_noKeyboard);
    wlr_seat_set_capabilities(m_seat, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    SetCursor("default");
}

Input::~Input()
{
    m_testTablet.reset();
    m_tablets.reset();
    m_keyboardFocus.Disconnect();
    m_tip.reset();
    wl_event_source_remove(m_dragTimer);
    wl_event_source_remove(m_cycleTimer);
    wl_event_source_remove(m_volumeTimer);
    wl_event_source_remove(m_securityTimer);
    if (m_moveTimer)
        wl_event_source_remove(m_moveTimer);
    if (m_stickyIdle)
        wl_event_source_remove(m_stickyIdle);
    m_keyboards.clear();
    wlr_keyboard_finish(&m_noKeyboard);
    // wlroots insists that nobody listens to a cursor that it destroys.
    for (auto* listener : { &m_motion, &m_motionAbsolute, &m_button, &m_axis, &m_frame })
        listener->Disconnect();
    wlr_xcursor_manager_destroy(m_cursorTheme);
    wlr_cursor_destroy(m_cursor);
}

void Input::MoveTo(double x, double y, std::uint32_t time)
{
    auto const before = std::exchange(m_absolute, std::pair { x, y }).value_or(std::pair { m_cursor->x, m_cursor->y });
    double dx = x - before.first;
    double dy = y - before.second;
    if (!Moved({ .pointer = nullptr, .time_msec = time, .delta_x = dx, .delta_y = dy, .unaccel_dx = dx, .unaccel_dy = dy }, dx, dy))
        return;
    if (!m_constraint) {
        dx = x - m_cursor->x;
        dy = y - m_cursor->y;
    }
    if (Confine(dx, dy) || m_constraint)
        wlr_cursor_move(m_cursor, nullptr, dx, dy);
    else
        wlr_cursor_warp_closest(m_cursor, nullptr, x, y);
    Motion(time);
    m_textCursor.Update();
}

// Programs of X11 that hold the pointer in its place want to know how far a pen goes, not
// where it is.
void Input::DragTo(double x, double y, double beforeX, double beforeY, std::uint32_t time)
{
    if (m_constraint) {
        m_absolute = std::pair { beforeX, beforeY };
        MoveTo(x, y, time);
    } else if (m_isPutBack) {
        m_absolute.reset();
        MoveTo(m_cursor->x + x - beforeX, m_cursor->y + y - beforeY, time);
    } else {
        MoveTo(x, y, time);
    }
}

// As if somebody had pressed these keys
void Input::TypeShortcut(std::uint32_t modifiers, xkb_keysym_t wanted)
{
    auto* keyboard = wlr_seat_get_keyboard(m_seat);
    if (!keyboard || !keyboard->keymap || !m_seat->keyboard_state.focused_surface)
        return;
    std::uint32_t code = 0;
    for (auto key = xkb_keymap_min_keycode(keyboard->keymap); !code && key <= xkb_keymap_max_keycode(keyboard->keymap); ++key) {
        xkb_keysym_t const* symbols = nullptr;
        int const count = xkb_keymap_key_get_syms_by_level(keyboard->keymap, key, keyboard->modifiers.group, 0, &symbols);
        if (count > 0 && symbols[0] == wanted)
            code = key;
    }
    if (code < 8)
        return;
    auto held = keyboard->modifiers;
    held.depressed = modifiers;
    timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    auto const time = std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000);
    wlr_seat_keyboard_notify_modifiers(m_seat, &held);
    wlr_seat_keyboard_notify_key(m_seat, time, code - 8, WL_KEYBOARD_KEY_STATE_PRESSED);
    wlr_seat_keyboard_notify_key(m_seat, time, code - 8, WL_KEYBOARD_KEY_STATE_RELEASED);
    wlr_seat_keyboard_notify_modifiers(m_seat, &keyboard->modifiers);
}

// Of a mouse that belongs to a tablet
void Input::MoveBy(wlr_input_device* device, double dx, double dy, std::uint32_t time)
{
    m_absolute.reset();
    if (!Moved({ .pointer = nullptr, .time_msec = time, .delta_x = dx, .delta_y = dy, .unaccel_dx = dx, .unaccel_dy = dy }, dx, dy))
        return;
    wlr_cursor_move(m_cursor, device, dx, dy);
    Motion(time);
    m_textCursor.Update();
}

void Input::EnableVirtualDevices()
{
    if (auto const* pipe = std::getenv("VITRE_TEST_TABLET"))
        m_testTablet = std::make_unique<TestTablet>(wl_display_get_event_loop(m_server.Display()), pipe, [this](wlr_input_device* device) { AddDevice(device); });
    auto* pointers = wlr_virtual_pointer_manager_v1_create(m_server.Display());
    m_newVirtualPointer.Connect(pointers->events.new_virtual_pointer, [this](void* data) {
        AddDevice(&static_cast<wlr_virtual_pointer_v1_new_pointer_event*>(data)->new_pointer->pointer.base);
    });
    auto* keyboards = wlr_virtual_keyboard_manager_v1_create(m_server.Display());
    m_newVirtualKeyboard.Connect(keyboards->events.new_virtual_keyboard, [this](void* data) {
        AddKeyboard(&static_cast<wlr_virtual_keyboard_v1*>(data)->keyboard);
    });
}

void Input::AddDevice(wlr_input_device* device)
{
    if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
        AddKeyboard(wlr_keyboard_from_input_device(device));
        return;
    }
    if (device->type == WLR_INPUT_DEVICE_SWITCH) {
        auto& lid = *m_switches.emplace_back(std::make_unique<Switch>());
        lid.device = device;
        lid.toggle.Connect(wlr_switch_from_input_device(device)->events.toggle, [this](void* data) {
            auto const* event = static_cast<wlr_switch_toggle_event*>(data);
            if (event->switch_type == WLR_SWITCH_TYPE_LID)
                m_server.Shell().SendShortcut(event->switch_state == WLR_SWITCH_STATE_ON ? ShellProtocol::Shortcut::LidClosed : ShellProtocol::Shortcut::LidOpened);
        });
        lid.destroy.Connect(device->events.destroy, [this, device](void*) {
            std::erase_if(m_switches, [&](auto const& other) { return other->device == device; });
        });
        return;
    }
    if (device->type == WLR_INPUT_DEVICE_TABLET || device->type == WLR_INPUT_DEVICE_TABLET_PAD) {
        m_tablets->Add(device);
        return;
    }
    if (device->type != WLR_INPUT_DEVICE_POINTER)
        return;
    if (wlr_input_device_is_libinput(device)) {
        auto* libinput = wlr_libinput_get_device_handle(device);
        if (libinput_device_config_tap_get_finger_count(libinput) > 0)
            libinput_device_config_tap_set_enabled(libinput, LIBINPUT_CONFIG_TAP_ENABLED);
        auto& mouse = *m_mice.emplace_back(std::make_unique<Mouse>());
        mouse.device = device;
        mouse.destroy.Connect(device->events.destroy, [this, device](void*) {
            std::erase_if(m_mice, [&](auto const& other) { return other->device == device; });
        });
        Configure(*device);
    }
    wlr_cursor_attach_input_device(m_cursor, device);
}

void Input::Configure(wlr_input_device& device) const
{
    auto* libinput = wlr_libinput_get_device_handle(&device);
    if (!libinput_device_config_accel_is_available(libinput))
        return;
    auto const profile = m_accelerated ? libinput_device_config_accel_get_default_profile(libinput) : LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT;
    if (libinput_device_config_accel_get_profiles(libinput) & profile)
        libinput_device_config_accel_set_profile(libinput, profile);
    libinput_device_config_accel_set_speed(libinput, m_speed / 5.0);
}

void Input::LoadSettings(ConfigFile const& settings)
{
    m_leftHanded = settings.GetBool("Mouse", "LeftHanded").value_or(false);
    m_lockTime = settings.GetBool("Mouse", "ClickLock").value_or(false) ? std::uint32_t(std::clamp(settings.GetInt("Mouse", "ClickLockTime").value_or(1200), 200, 2200)) : 0;
    m_doubleClickTime = std::uint32_t(std::clamp(settings.GetInt("Mouse", "DoubleClickTime").value_or(500), 100, 2000));
    m_speed = std::clamp(settings.GetInt("Mouse", "Speed").value_or(0), -5, 5);
    m_accelerated = settings.GetBool("Mouse", "Acceleration").value_or(true);
    for (auto const& mouse : m_mice)
        Configure(*mouse->device);
    m_tablets->Load(settings);

    m_repeatDelay = std::clamp(settings.GetInt("Keyboard", "RepeatDelay").value_or(500), 100, 2000);
    m_repeatRate = std::clamp(settings.GetInt("Keyboard", "RepeatRate").value_or(30), 1, 100);
    std::string layout;
    for (auto const* key : { "Layout", "Variant", "Options" })
        layout += settings.Get("Keyboard", key).value_or("") + '\n';
    bool const isNew = std::exchange(m_layout, layout) != layout;
    for (auto const& entry : m_keyboards) {
        // A virtual keyboard brings its own keymap.
        if (isNew && !wlr_input_device_get_virtual_keyboard(&entry->keyboard->base))
            ApplyLayout(entry->keyboard);
        else
            wlr_keyboard_set_repeat_info(entry->keyboard, m_repeatRate, m_repeatDelay);
    }
    m_toggleSounds = settings.GetBool("Accessibility", "ToggleKeys").value_or(false);
    m_bounceTime = std::clamp(settings.GetInt("Accessibility", "BounceTime").value_or(0), 0, 2000);
    m_mouseKeys = settings.GetBool("Accessibility", "MouseKeys").value_or(false);
    m_mouseKeySpeed = std::clamp(settings.GetInt("Accessibility", "MouseKeysSpeed").value_or(5), 1, 10);
    m_stickyKeys = settings.GetBool("Accessibility", "StickyKeys").value_or(false);
    if (!m_stickyKeys && (m_latched || m_lockedDown)) {
        m_latched = m_lockedDown = 0;
        for (auto const& entry : m_keyboards)
            ApplySticky(entry->keyboard);
    }
}

static std::uint32_t ModifierOf(std::uint32_t code)
{
    switch (code) {
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT:
        return WLR_MODIFIER_SHIFT;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:
        return WLR_MODIFIER_CTRL;
    case KEY_LEFTALT:
        return WLR_MODIFIER_ALT;
    case KEY_LEFTMETA:
    case KEY_RIGHTMETA:
        return WLR_MODIFIER_LOGO;
    default:
        return 0;
    }
}

void Input::ApplySticky(wlr_keyboard* keyboard)
{
    static constexpr std::uint32_t all = WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO;
    auto const& now = keyboard->modifiers;
    // A lock would not count for our own shortcuts, so both are latched.
    wlr_keyboard_notify_modifiers(keyboard, now.depressed, (now.latched & ~all) | m_latched | m_lockedDown, now.locked & ~all, now.group);
}

// One at a time: a modifier that is pressed alone counts for the next key, and
// one that is pressed twice until it is pressed again.
void Input::StickyKey(wlr_keyboard_key_event const& event)
{
    auto const modifier = ModifierOf(event.keycode);
    bool const down = event.state == WL_KEYBOARD_KEY_STATE_PRESSED;
    bool changed = false;
    if (down) {
        m_stickyCandidate = modifier && !m_stickyCandidate ? event.keycode : 0;
        if (!modifier && m_latched)
            m_unlatchAfter = event.keycode;
    } else if (modifier && m_stickyCandidate == event.keycode) {
        m_stickyCandidate = 0;
        if (m_lockedDown & modifier)
            m_lockedDown &= ~modifier;
        else if (m_latched & modifier) {
            m_latched &= ~modifier;
            m_lockedDown |= modifier;
        } else {
            m_latched |= modifier;
        }
        changed = true;
    } else if (m_unlatchAfter && m_unlatchAfter == event.keycode) {
        m_unlatchAfter = 0;
        m_latched = 0;
        changed = true;
    }
    // wlroots itself looks at the key only after this.
    if (changed && !m_stickyIdle) {
        m_stickyIdle = wl_event_loop_add_idle(wl_display_get_event_loop(m_server.Display()), [](void* data) {
            auto* self = static_cast<Input*>(data);
            self->m_stickyIdle = nullptr;
            if (auto* current = wlr_seat_get_keyboard(self->m_seat))
                self->ApplySticky(current); }, this);
    }
}

void Input::PressButton(std::uint32_t button, bool down, std::uint32_t time)
{
    // Not swapped for left-handed people: the keys stay where they are.
    wlr_pointer_button_event event {};
    event.time_msec = time;
    event.button = m_leftHanded && button != BTN_MIDDLE ? (button == BTN_LEFT ? BTN_RIGHT : BTN_LEFT) : button;
    event.state = down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED;
    ButtonEvent(event);
    wlr_seat_pointer_notify_frame(m_seat);
}

// As in Windows, with Num Lock on: 1 to 9 move, 5 clicks, + clicks twice, 0
// holds the button down and the comma releases it. The three keys above choose
// the button.
bool Input::MouseKey(Keyboard const& keyboard, wlr_keyboard_key_event const& event)
{
    auto const& state = keyboard.keyboard->modifiers;
    bool const down = event.state == WL_KEYBOARD_KEY_STATE_PRESSED;
    if (!down) {
        m_moving.erase(event.keycode);
        return false; // it is swallowed if it was before
    }
    if (!m_mouseKeys || !((state.locked | state.latched) & WLR_MODIFIER_MOD2) || m_server.Lock().IsLocked())
        return false;
    if (!m_keyButton)
        m_keyButton = BTN_LEFT;
    switch (event.keycode) {
    case KEY_KP1:
    case KEY_KP2:
    case KEY_KP3:
    case KEY_KP4:
    case KEY_KP6:
    case KEY_KP7:
    case KEY_KP8:
    case KEY_KP9:
        if (m_moving.empty()) {
            m_moveSteps = 0;
            m_moving.insert(event.keycode);
            MoveWithKeys();
        }
        m_moving.insert(event.keycode);
        return true;
    case KEY_KPSLASH:
        m_keyButton = BTN_LEFT;
        return true;
    case KEY_KPASTERISK:
        m_keyButton = BTN_MIDDLE;
        return true;
    case KEY_KPMINUS:
        m_keyButton = BTN_RIGHT;
        return true;
    case KEY_KP5:
    case KEY_KPPLUS:
        for (int i = 0; i < (event.keycode == KEY_KP5 ? 1 : 2); ++i) {
            PressButton(m_keyButton, true, event.time_msec);
            PressButton(m_keyButton, false, event.time_msec);
        }
        return true;
    case KEY_KP0:
    case KEY_KPDOT:
        PressButton(m_keyButton, event.keycode == KEY_KP0, event.time_msec);
        return true;
    default:
        return false;
    }
}

void Input::MoveWithKeys()
{
    static constexpr int interval = 16;
    if (m_moving.empty())
        return;
    int dx = 0;
    int dy = 0;
    for (auto const key : m_moving) {
        dx += (key == KEY_KP3 || key == KEY_KP6 || key == KEY_KP9) - (key == KEY_KP1 || key == KEY_KP4 || key == KEY_KP7);
        dy += (key == KEY_KP1 || key == KEY_KP2 || key == KEY_KP3) - (key == KEY_KP7 || key == KEY_KP8 || key == KEY_KP9);
    }
    // One pixel for a tap, and faster the longer it is held
    double const step = m_moveSteps == 0 ? 1 : std::min(1.0 + m_moveSteps / 15.0, 1.0) + std::min(m_moveSteps / 60.0, 1.0) * 2 * m_mouseKeySpeed;
    ++m_moveSteps;
    m_server.NotifyActivity();
    wlr_cursor_move(m_cursor, nullptr, std::clamp(dx, -1, 1) * step, std::clamp(dy, -1, 1) * step);
    Refresh();
    m_textCursor.Update();
    wlr_seat_pointer_notify_frame(m_seat);
    if (!m_moveTimer) {
        m_moveTimer = wl_event_loop_add_timer(wl_display_get_event_loop(m_server.Display()), [](void* data) {
            static_cast<Input*>(data)->MoveWithKeys();
            return 0; }, this);
    }
    wl_event_source_timer_update(m_moveTimer, m_moveSteps == 1 ? 250 : interval);
}

void Input::ApplyLayout(wlr_keyboard* keyboard) const
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const layout = settings.Get("Keyboard", "Layout").value_or("");
    auto const variant = settings.Get("Keyboard", "Variant").value_or("");
    auto const options = settings.Get("Keyboard", "Options").value_or("");
    xkb_rule_names names {};
    // Null means the system's default, or $XKB_DEFAULT_LAYOUT and so on.
    names.layout = layout.empty() ? nullptr : layout.c_str();
    names.variant = variant.empty() ? nullptr : variant.c_str();
    names.options = options.empty() ? nullptr : options.c_str();
    auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    auto* keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!keymap) {
        wlr_log(WLR_ERROR, "Invalid keyboard layout '%s', using the default", layout.c_str());
        keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
    }
    wlr_keyboard_set_keymap(keyboard, keymap);
    xkb_keymap_unref(keymap);
    xkb_context_unref(context);
    wlr_keyboard_set_repeat_info(keyboard, m_repeatRate, m_repeatDelay);
}

void Input::AddKeyboard(wlr_keyboard* keyboard)
{
    // A virtual keyboard brings its own keymap.
    if (!wlr_input_device_get_virtual_keyboard(&keyboard->base))
        ApplyLayout(keyboard);

    auto entry = std::make_unique<Keyboard>();
    auto* k = entry.get();
    k->keyboard = keyboard;
    k->key.Connect(keyboard->events.key, [this, k](void* data) { Key(*k, *static_cast<wlr_keyboard_key_event*>(data)); });
    k->modifiers.Connect(keyboard->events.modifiers, [this, k](void*) {
        if (m_isSharingLocks)
            return;
        ShareLocks(*k->keyboard);
        wlr_seat_set_keyboard(m_seat, k->keyboard);
        wlr_seat_keyboard_notify_modifiers(m_seat, &k->keyboard->modifiers);
        if (!(wlr_keyboard_get_modifiers(k->keyboard) & m_server.CycleModifier()))
            m_server.EndCycle(true);
        // Caps Lock and Num Lock
        auto const locks = k->keyboard->modifiers.locked & (WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
        if (auto const before = std::exchange(m_lastLocks, locks); m_toggleSounds && before != locks)
            Sound::Play(locks & ~before ? "SystemAsterisk" : "SystemDefault");
    });
    k->destroy.Connect(keyboard->base.events.destroy, [this, k](void*) {
        bool const current = wlr_seat_get_keyboard(m_seat) == k->keyboard;
        std::erase_if(m_keyboards, [k](auto const& other) { return other.get() == k; });
        if (current)
            wlr_seat_set_keyboard(m_seat, m_keyboards.empty() ? &m_noKeyboard : m_keyboards.back()->keyboard);
    });
    auto const* before = wlr_seat_get_keyboard(m_seat);
    m_keyboards.push_back(std::move(entry));
    if (before && before != &m_noKeyboard)
        ShareLocks(*before);
    wlr_seat_set_keyboard(m_seat, keyboard);
}

// Caps Lock, Num Lock and the chosen layout are those of all keyboards, and so
// are their lights: some programs take a keyboard for themselves, and pass its
// keys on through one of their own that has none.
void Input::ShareLocks(wlr_keyboard const& from)
{
    // One that brings its own keymap may count them differently.
    auto const isOwn = [](wlr_keyboard const& keyboard) { return !wlr_input_device_get_virtual_keyboard(const_cast<wlr_input_device*>(&keyboard.base)); };
    if (!isOwn(from))
        return;
    m_isSharingLocks = true;
    for (auto const& entry : m_keyboards) {
        auto* other = entry->keyboard;
        auto const& now = other->modifiers;
        if (other != &from && isOwn(*other) && (now.locked != from.modifiers.locked || now.group != from.modifiers.group))
            wlr_keyboard_notify_modifiers(other, now.depressed, now.latched, from.modifiers.locked, from.modifiers.group);
    }
    m_isSharingLocks = false;
}

void Input::FocusKeyboard(wlr_surface* surface)
{
    if (m_server.Lock().IsLocked()) {
        // Windows still come and go behind it, but must not see any keys.
        surface = m_server.Lock().KeyboardSurface();
        if (wlr_seat_keyboard_has_grab(m_seat))
            wlr_seat_keyboard_end_grab(m_seat);
    }
    if (!surface) {
        wlr_seat_keyboard_notify_clear_focus(m_seat);
        return;
    }
    auto* keyboard = wlr_seat_get_keyboard(m_seat);
    std::vector<std::uint32_t> held;
    if (keyboard)
        held.assign(keyboard->keycodes, keyboard->keycodes + keyboard->num_keycodes);
    // The window will not learn when keys of our shortcuts are released, such as
    // the Tab of Alt+Tab. Xwayland would repeat them forever.
    for (auto const& entry : m_keyboards) {
        if (entry->keyboard == keyboard)
            std::erase_if(held, [&](auto key) { return entry->swallowed.contains(key); });
    }
    wlr_seat_keyboard_notify_enter(m_seat, surface, held.data(), held.size(), keyboard ? &keyboard->modifiers : nullptr);
}

void Input::Key(Keyboard& keyboard, wlr_keyboard_key_event const& event)
{
    m_server.NotifyActivity();
    // Before anything else could take it: other keys that are held, menus, programs that
    // grab the keyboard, and the aids for typing.
    if (IsSecurityKey(event)) {
        keyboard.swallowed.insert(event.keycode);
        AskForSecurity();
        return;
    }
    if (m_bounceTime) {
        // Pressed again by a hand that shakes
        if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
            m_released[event.keycode] = event.time_msec;
        } else if (auto const it = m_released.find(event.keycode); it != m_released.end() && event.time_msec - it->second < std::uint32_t(m_bounceTime)) {
            keyboard.swallowed.insert(event.keycode);
            return;
        }
    }
    if (m_stickyKeys)
        StickyKey(event);
    if (MouseKey(keyboard, event)) {
        keyboard.swallowed.insert(event.keycode);
        return;
    }
    bool const isSuper = event.keycode == KEY_LEFTMETA || event.keycode == KEY_RIGHTMETA;
    bool const openMenu = isSuper && m_superAlone && event.state == WL_KEYBOARD_KEY_STATE_RELEASED;
    m_superAlone = isSuper && event.state == WL_KEYBOARD_KEY_STATE_PRESSED && m_grab == Grab::None;
    wl_event_source_timer_update(m_cycleTimer, 0); // any other key ends it, too
    if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        m_server.Shell().KeyReleased(event.keycode, event.time_msec);
        if (event.keycode == m_volumeKey) {
            m_volumeKey = 0;
            wl_event_source_timer_update(m_volumeTimer, 0);
        }
        if (keyboard.swallowed.erase(event.keycode))
            return;
    } else if (keyboard.keyboard->xkb_state) {
        auto const modifiers = wlr_keyboard_get_modifiers(keyboard.keyboard);
        // Once as typed, and once ignoring Shift, so that Shift+Tab is Tab.
        xkb_keysym_t const* typed = nullptr;
        int const count = xkb_state_key_get_syms(keyboard.keyboard->xkb_state, event.keycode + 8, &typed);
        xkb_keysym_t const* plain = nullptr;
        auto const layout = xkb_state_key_get_layout(keyboard.keyboard->xkb_state, event.keycode + 8);
        int const plainCount = xkb_keymap_key_get_syms_by_level(keyboard.keyboard->keymap, event.keycode + 8, layout, 0, &plain);
        bool handled = false;
        // Not every layout knows those of laptops.
        if (auto const symbol = VolumeSymbol(event.keycode); symbol && count == 0 && !wlr_input_device_get_virtual_keyboard(&keyboard.keyboard->base))
            handled = HandleBinding(modifiers, symbol);
        else if (count == 1 && (typed[0] == XKB_KEY_XF86AudioRaiseVolume || typed[0] == XKB_KEY_XF86AudioLowerVolume || typed[0] == XKB_KEY_XF86AudioMute || typed[0] == XKB_KEY_XF86AudioMicMute)) {
            // Some laptops tell of one press twice, as a key and as a button of the case. The
            // second would turn the sound on again.
            bool const isEcho = typed[0] == m_volumeSymbol && m_volumeKeyboard != &keyboard && event.time_msec - m_volumeTime < 100;
            m_volumeSymbol = typed[0];
            m_volumeKeyboard = &keyboard;
            m_volumeTime = event.time_msec;
            if (isEcho) {
                keyboard.swallowed.insert(event.keycode);
                return;
            }
            if (typed[0] == XKB_KEY_XF86AudioRaiseVolume || typed[0] == XKB_KEY_XF86AudioLowerVolume) {
                m_volumeKey = event.keycode;
                wl_event_source_timer_update(m_volumeTimer, m_repeatDelay);
            }
        }
        for (int i = 0; i < count && !handled; ++i)
            handled = HandleBinding(modifiers, typed[i]);
        for (int i = 0; i < plainCount && !handled; ++i)
            handled = HandleBinding(modifiers, plain[i]);
        if (!handled && !m_server.Lock().IsLocked()) {
            for (auto const symbols : { std::span(typed, std::size_t(std::max(0, count))), std::span(plain, std::size_t(std::max(0, plainCount))) }) {
                for (auto const symbol : symbols)
                    handled = handled || m_server.Shell().KeyPressed(event.keycode, modifiers, symbol, event.time_msec);
            }
        }
        if (handled) {
            keyboard.swallowed.insert(event.keycode);
            return;
        }
    }
    wlr_seat_set_keyboard(m_seat, keyboard.keyboard);
    wlr_seat_keyboard_notify_key(m_seat, event.time_msec, event.keycode, event.state);
    if (auto* focused = m_server.FocusedToplevel(); focused && event.state == WL_KEYBOARD_KEY_STATE_PRESSED && m_seat->keyboard_state.focused_surface == focused->Surface())
        focused->Touched();
    if (openMenu && !m_server.Lock().IsLocked())
        m_server.RequestSystemMenu();
}

// By the keys themselves and those of all keyboards, whatever their layout and whatever
// else is pressed
bool Input::IsSecurityKey(wlr_keyboard_key_event const& event) const
{
    if (event.state != WL_KEYBOARD_KEY_STATE_PRESSED || (event.keycode != KEY_DELETE && event.keycode != KEY_KPDOT) || m_server.Lock().IsLocked() || m_server.IsEnding())
        return false;
    std::uint32_t held = m_latched | m_lockedDown;
    for (auto const& entry : m_keyboards) {
        for (std::size_t i = 0; i < entry->keyboard->num_keycodes; ++i)
            held |= ModifierOf(entry->keyboard->keycodes[i]);
    }
    return (held & WLR_MODIFIER_CTRL) && (held & WLR_MODIFIER_ALT);
}

void Input::AskForSecurity()
{
    m_server.CloseMenu();
    CancelEverything(); // also what a program holds
    m_server.LetNextLayerFocus();
    m_server.Shell().SendShortcut(ShellProtocol::Shortcut::Security);
    // The taskbar shows it. If that hangs, Task Manager is of more use than nothing.
    wl_event_source_timer_update(m_securityTimer, 3000);
}

void Input::RepeatVolume()
{
    HandleBinding(0, m_volumeSymbol);
    // Not as fast as letters, or it is loud at once.
    wl_event_source_timer_update(m_volumeTimer, 80);
}

xkb_keysym_t Input::VolumeSymbol(std::uint32_t keycode)
{
    switch (keycode) {
    case KEY_VOLUMEUP:
        return XKB_KEY_XF86AudioRaiseVolume;
    case KEY_VOLUMEDOWN:
        return XKB_KEY_XF86AudioLowerVolume;
    case KEY_MUTE:
        return XKB_KEY_XF86AudioMute;
    case KEY_MICMUTE:
        return XKB_KEY_XF86AudioMicMute;
    default:
        return XKB_KEY_NoSymbol;
    }
}

void Input::RepeatCycle()
{
    if (m_server.CycleModifier() != WLR_MODIFIER_LOGO)
        return;
    m_server.CycleFocus(m_cycleDirection);
    // Each step can be seen, however fast letters are repeated.
    wl_event_source_timer_update(m_cycleTimer, std::max(1000 / m_repeatRate, int(Motion::StepTime * WindowMotions::Slowness())));
}

bool Input::HandleMenuKey(xkb_keysym_t key)
{
    switch (key) {
    case XKB_KEY_Up:
        m_server.Menu()->MoveSelection(-1);
        break;
    case XKB_KEY_Down:
        m_server.Menu()->MoveSelection(1);
        break;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter: {
        auto const action = m_server.Menu()->SelectedAction();
        if (action)
            m_server.CloseMenu(true);
        EndGrab();
        if (action)
            action();
        break;
    }
    case XKB_KEY_Escape:
        EndGrab();
        break;
    default:
        break;
    }
    return true; // the menu gets every key
}

bool Input::HandleBinding(std::uint32_t modifiers, xkb_keysym_t key)
{
    if (key >= XKB_KEY_XF86Switch_VT_1 && key <= XKB_KEY_XF86Switch_VT_12) {
        if (m_server.Session())
            wlr_session_change_vt(m_server.Session(), key - XKB_KEY_XF86Switch_VT_1 + 1);
        return true;
    }
    if (key == XKB_KEY_XF86AudioRaiseVolume)
        return m_server.Shell().SendVolumeKey(ShellProtocol::VolumeKey::Up);
    if (key == XKB_KEY_XF86AudioLowerVolume)
        return m_server.Shell().SendVolumeKey(ShellProtocol::VolumeKey::Down);
    if (key == XKB_KEY_XF86AudioMute)
        return m_server.Shell().SendVolumeKey(ShellProtocol::VolumeKey::Mute);
    // The buttons of the case. The taskbar knows what they do.
    static constexpr std::pair<xkb_keysym_t, ShellProtocol::Shortcut> buttons[] = {
        { XKB_KEY_XF86PowerOff, ShellProtocol::Shortcut::PowerButton },
        { XKB_KEY_XF86Sleep, ShellProtocol::Shortcut::SleepButton },
        { XKB_KEY_XF86Suspend, ShellProtocol::Shortcut::SleepButton },
        { XKB_KEY_XF86MonBrightnessUp, ShellProtocol::Shortcut::Brighter },
        { XKB_KEY_XF86MonBrightnessDown, ShellProtocol::Shortcut::Darker },
        { XKB_KEY_XF86AudioMicMute, ShellProtocol::Shortcut::Microphone },
    };
    for (auto const& [button, shortcut] : buttons) {
        if (key == button) {
            m_server.Shell().SendShortcut(shortcut);
            return true;
        }
    }
    if (m_server.Lock().IsLocked())
        return false;
    // Not through the taskbar, so that it works whatever hangs.
    if ((modifiers & WLR_MODIFIER_CTRL) && (modifiers & WLR_MODIFIER_SHIFT) && !(modifiers & (WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO)) && key == XKB_KEY_Escape) {
        m_server.CloseMenu();
        CancelEverything(); // also the menu of a program that hangs
        m_server.RunOwn("SystemMonitor");
        return true;
    }
    if (m_server.Menu())
        return HandleMenuKey(key);

    static constexpr std::uint32_t relevant = WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO;
    modifiers &= relevant;
    bool const shift = modifiers & WLR_MODIFIER_SHIFT;
    auto const withoutShift = modifiers & ~std::uint32_t(WLR_MODIFIER_SHIFT);
    auto* window = m_server.FocusedToplevel();

    if (withoutShift == WLR_MODIFIER_ALT && (key == XKB_KEY_Tab || key == XKB_KEY_ISO_Left_Tab)) {
        m_server.CycleFocus(shift ? -1 : 1);
        return true;
    }
    if (withoutShift == WLR_MODIFIER_LOGO && (key == XKB_KEY_Tab || key == XKB_KEY_ISO_Left_Tab) && m_server.CycleInSpace(shift ? -1 : 1)) {
        m_cycleDirection = shift ? -1 : 1;
        wl_event_source_timer_update(m_cycleTimer, m_repeatDelay);
        return true;
    }
    if (m_server.IsCycling()) {
        if (key == XKB_KEY_Escape)
            m_server.EndCycle(false);
        else if (key == XKB_KEY_Left || key == XKB_KEY_Right || key == XKB_KEY_Up || key == XKB_KEY_Down)
            m_server.CycleFocus(key == XKB_KEY_Left || key == XKB_KEY_Up ? -1 : 1);
        return true; // no other key does anything
    }
    if (modifiers == WLR_MODIFIER_ALT && key == XKB_KEY_F4) {
        if (window)
            window->AskToClose();
        return true;
    }
    if (withoutShift == (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
        if (key == XKB_KEY_BackSpace && !shift) {
            m_server.Quit();
            return true;
        }
        if (key == XKB_KEY_Left || key == XKB_KEY_Right || key == XKB_KEY_Up || key == XKB_KEY_Down) {
            // As in SerenityOS, it ends at the edges.
            int const columns = m_server.WorkspaceColumns();
            int const row = m_server.CurrentWorkspace() / columns + (key == XKB_KEY_Down) - (key == XKB_KEY_Up);
            int const column = m_server.CurrentWorkspace() % columns + (key == XKB_KEY_Right) - (key == XKB_KEY_Left);
            if (row < 0 || row >= m_server.WorkspaceRows() || column < 0 || column >= columns)
                return true;
            int const target = row * columns + column;
            if (shift && window)
                window->SetWorkspace(target);
            m_server.SwitchWorkspace(target);
            if (shift && window)
                m_server.Focus(window);
            return true;
        }
    }
    if (key == XKB_KEY_Print) {
        // The whole desktop, the screen with the pointer, a part or the current
        // window.
        using Kind = ShellProtocol::Screenshot;
        if (modifiers == WLR_MODIFIER_CTRL)
            return m_server.Shell().RequestScreenshot(Kind::Screen);
        if (modifiers == 0 || modifiers == WLR_MODIFIER_SHIFT || modifiers == WLR_MODIFIER_ALT)
            return m_server.Shell().RequestScreenshot(modifiers == 0 ? Kind::Desktop : shift ? Kind::Region : Kind::Window);
    }
    // As in later versions of Windows: a part of the screen, to paste elsewhere.
    if (modifiers == (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT) && key == XKB_KEY_s)
        return m_server.Shell().RequestScreenshot(ShellProtocol::Screenshot::RegionToClipboard);
    if (modifiers == WLR_MODIFIER_LOGO && key == XKB_KEY_d) {
        m_server.ToggleShowDesktop();
        return true;
    }
    if (key == XKB_KEY_Escape && m_grab == Grab::Move) {
        EndGrab();
        return true;
    }
    if (modifiers == WLR_MODIFIER_LOGO && (key == XKB_KEY_r || key == XKB_KEY_e || key == XKB_KEY_f)) {
        using Shortcut = ShellProtocol::Shortcut;
        m_server.Shell().SendShortcut(key == XKB_KEY_r ? Shortcut::Run : key == XKB_KEY_e ? Shortcut::Explorer : Shortcut::Search);
        return true;
    }
    if (modifiers == WLR_MODIFIER_LOGO && key == XKB_KEY_l) {
        m_server.Shell().RequestLock();
        return true;
    }
    if (modifiers == WLR_MODIFIER_LOGO && window && m_server.SnapsWindows() && key == XKB_KEY_Home) {
        m_server.HideOthers(*window);
        return true;
    }
    if (modifiers == WLR_MODIFIER_LOGO && window) {
        using P = Toplevel::Placement;
        auto const toggle = [&](P placement) { window->SetPlacement(window->GetPlacement() == placement ? P::Floating : placement); };
        switch (key) {
        case XKB_KEY_Up:
            toggle(P::Maximized);
            return true;
        case XKB_KEY_Down:
            if (XdgPaths::IsSince("7") && window->GetPlacement() != P::Floating && window->GetPlacement() != P::Fullscreen)
                window->SetPlacement(P::Floating);
            else
                window->SetMinimized(true);
            return true;
        case XKB_KEY_Left:
            toggle(P::LeftHalf);
            return true;
        case XKB_KEY_Right:
            toggle(P::RightHalf);
            return true;
        default:
            break;
        }
    }
    return false;
}

Input::Target Input::TargetAt(double x, double y) const
{
    Target target;
    auto* node = wlr_scene_node_at(&m_server.Scene()->tree.node, x, y, &target.x, &target.y);
    if (!node)
        return target;
    if (node->type == WLR_SCENE_NODE_BUFFER) {
        if (auto* surface = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node)))
            target.surface = surface->surface;
    }
    for (; node; node = node->parent ? &node->parent->node : nullptr) {
        if (node->data) {
            target.owner = static_cast<SceneOwner*>(node->data);
            break;
        }
    }
    return target;
}

void Input::ReloadCursorTheme()
{
    auto* old = std::exchange(m_cursorTheme, wlr_xcursor_manager_create(std::getenv("XCURSOR_THEME"), 24));
    m_textCursor.Hide(); // its image goes away with the theme
    if (auto const name = std::exchange(m_cursorName, {}); !name.empty())
        SetCursor(name.c_str());
    wlr_xcursor_manager_destroy(old);
}

void Input::SetCursor(char const* name)
{
    if (m_cursorName == name)
        return;
    m_cursorName = name;
    ShowCursor(name);
}

void Input::HideCursor()
{
    m_textCursor.Hide();
    m_cursorName.clear();
    wlr_cursor_unset_image(m_cursor);
}

void Input::ShowCursor(char const* name)
{
    if (m_tablets && m_grab == Grab::None && !m_seat->drag && m_tablets->HasCursor()) {
        m_textCursor.Hide();
        m_tablets->DrawCursor();
        return;
    }
    if (!m_textCursor.Show(m_cursorTheme, name))
        wlr_cursor_set_xcursor(m_cursor, m_cursorTheme, name);
}

void Input::UpdateDragCursor()
{
    auto const* source = m_seat->drag->source;
    bool const accepted = source && source->accepted && source->current_dnd_action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    SetCursor(accepted ? "copy" : "not-allowed");
}

void Input::HoverFrame(Toplevel* toplevel, Frame::Hit const& hit)
{
    if (m_hovered && m_hovered != toplevel)
        m_hovered->SetButtons(-1, -1);
    m_hovered = toplevel;
    if (toplevel)
        toplevel->SetButtons(hit.button, -1);
    m_tip->Hover(toplevel, hit.button);
}

void Input::Refresh()
{
    timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    Motion(std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000));
}

static char const* CursorForEdges(std::uint32_t edges)
{
    switch (edges) {
    case WLR_EDGE_TOP:
        return "n-resize";
    case WLR_EDGE_BOTTOM:
        return "s-resize";
    case WLR_EDGE_LEFT:
        return "w-resize";
    case WLR_EDGE_RIGHT:
        return "e-resize";
    case WLR_EDGE_TOP | WLR_EDGE_LEFT:
        return "nw-resize";
    case WLR_EDGE_TOP | WLR_EDGE_RIGHT:
        return "ne-resize";
    case WLR_EDGE_BOTTOM | WLR_EDGE_LEFT:
        return "sw-resize";
    case WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT:
        return "se-resize";
    default:
        return "default";
    }
}

static bool IsOfX11(wlr_surface* surface) { return wlr_xwayland_surface_try_from_wlr_surface(surface); }

bool Input::Moved(wlr_pointer_motion_event const& event, double& dx, double& dy)
{
    double relativeX = dx;
    double relativeY = dy;
    if (m_constraint && m_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED && IsOfX11(m_constraint->surface)) {
        // X only knows whole pixels, and forgets the rest each time that a program puts the pointer
        // back. A slow mouse would never get anywhere then.
        m_rest.x += dx;
        m_rest.y += dy;
        relativeX = std::floor(m_rest.x);
        relativeY = std::floor(m_rest.y);
        m_rest.x -= relativeX;
        m_rest.y -= relativeY;
    }
    wlr_relative_pointer_manager_v1_send_relative_motion(m_relativePointers, m_seat, std::uint64_t(event.time_msec) * 1000,
        relativeX, relativeY, event.unaccel_dx, event.unaccel_dy);
    if (!m_constraint)
        UpdateConstraint(); // the pointer may have reached its region
    if (!m_constraint || m_grab != Grab::None)
        return true;
    if (m_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED)
        return false;
    double const x = m_seat->pointer_state.sx;
    double const y = m_seat->pointer_state.sy;
    double toX = x;
    double toY = y;
    if (!wlr_region_confine(&m_constraint->region, x, y, x + dx, y + dy, &toX, &toY))
        return true; // the region changed, and the pointer is not in it
    dx = toX - x;
    dy = toY - y;
    return true;
}

// Only the window that the user works with may hold the pointer, and only while
// the pointer is on it. Hence it is free as soon as another window, the start
// menu or the lock screen gets the keyboard.
void Input::UpdateConstraint()
{
    auto* surface = m_seat->pointer_state.focused_surface;
    auto* wanted = surface ? wlr_pointer_constraints_v1_constraint_for_surface(m_constraints, surface, m_seat) : nullptr;
    if (wanted) {
        auto* keyboard = m_seat->keyboard_state.focused_surface;
        auto const* toplevel = m_server.ToplevelFor(surface);
        if (toplevel && (!keyboard || m_server.ToplevelFor(keyboard) != toplevel))
            wanted = nullptr;
    }
    if (wanted == m_constraint)
        return;
    EndConstraint();
    // It waits until the pointer is where the program wants it.
    if (!wanted || !pixman_region32_contains_point(&wanted->region, int(std::floor(m_seat->pointer_state.sx)), int(std::floor(m_seat->pointer_state.sy)), nullptr))
        return;
    m_constraint = wanted;
    m_constraintDestroy.Connect(wanted->events.destroy, [this](void*) { EndConstraint(); });
    auto const& at = m_seat->pointer_state;
    m_rest = { at.sx - std::floor(at.sx), at.sy - std::floor(at.sy) };
    wlr_pointer_constraint_v1_send_activated(wanted);
}

void Input::EndConstraint()
{
    auto* constraint = std::exchange(m_constraint, nullptr);
    if (!constraint)
        return;
    m_constraintDestroy.Disconnect();
    // Where the program drew a pointer of its own meanwhile.
    if (auto const& hint = constraint->current.cursor_hint; constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED && hint.enabled
        && m_seat->pointer_state.focused_surface == constraint->surface
        && pixman_region32_contains_point(&constraint->surface->input_region, int(std::floor(hint.x)), int(std::floor(hint.y)), nullptr)) {
        bool const isOfX11 = IsOfX11(constraint->surface);
        double const x = isOfX11 ? std::floor(hint.x) + m_rest.x : hint.x;
        double const y = isOfX11 ? std::floor(hint.y) + m_rest.y : hint.y;
        wlr_cursor_warp(m_cursor, nullptr, m_cursor->x - m_seat->pointer_state.sx + x, m_cursor->y - m_seat->pointer_state.sy + y);
        wlr_seat_pointer_warp(m_seat, x, y);
        m_isPutBack = m_seat->pointer_state.button_count > 0;
    }
    if (m_xConfinement)
        m_xConfinement->Hurry();
    // Harmless if it is being destroyed. If not, it may be now.
    wlr_pointer_constraint_v1_send_deactivated(constraint);
}

// At the edges of the screens, the pointer would stop only a fraction of a pixel
// before the end, which programs round up to a place outside of their window.
void Input::StayOnPixels()
{
    auto* layout = m_server.OutputLayout();
    double const x = std::floor(m_cursor->x);
    double const y = std::floor(m_cursor->y);
    double const inX = wlr_output_layout_output_at(layout, x + 1, y) ? m_cursor->x : x;
    double const inY = wlr_output_layout_output_at(layout, x, y + 1) ? m_cursor->y : y;
    if ((inX != m_cursor->x || inY != m_cursor->y) && wlr_output_layout_output_at(layout, inX, inY))
        wlr_cursor_warp(m_cursor, nullptr, inX, inY);
}

void Input::Motion(std::uint32_t time)
{
    StayOnPixels();
    double const x = m_cursor->x;
    double const y = m_cursor->y;
    int const dx = int(x - m_grabX);
    int const dy = int(y - m_grabY);

    switch (m_grab) {
    case Grab::Move:
        if (m_grabbed->GetPlacement() != Toplevel::Placement::Floating) {
            if (std::abs(dx) < 8 && std::abs(dy) < 8)
                return;
            // Pull it loose, with the titlebar still under the pointer.
            m_grabFraction = std::clamp((m_grabX - m_grabBox.x) / std::max(1, m_grabBox.width), 0.0, 1.0);
            m_grabbed->PullLoose();
        }
        if (m_grabFraction >= 0)
            HoldPulledLoose();
        else
            m_grabbed->MoveTo(m_grabBox.x + dx, m_grabBox.y + dy);
        if (m_server.SnapsWindows()) {
            wlr_box target {};
            if (auto const placement = PlacementAtEdge()) {
                target = m_server.OutputUnderCursor()->UsableArea();
                if (*placement != Toplevel::Placement::Maximized)
                    target.width /= 2;
                if (*placement == Toplevel::Placement::RightHalf)
                    target.x += target.width;
            }
            m_server.Snap().MoveTo(target, *m_grabbed, int(x), int(y));
            WatchShaking();
        }
        return;
    case Grab::Resize: {
        int width = m_grabBox.width;
        int height = m_grabBox.height;
        if (m_grabEdges & WLR_EDGE_LEFT)
            width -= dx;
        else if (m_grabEdges & WLR_EDGE_RIGHT)
            width += dx;
        if (m_grabEdges & WLR_EDGE_TOP)
            height -= dy;
        else if (m_grabEdges & WLR_EDGE_BOTTOM)
            height += dy;
        m_grabbed->ResizeTo(width, height);
        return;
    }
    case Grab::TitleButton: {
        bool const over = m_grabbed->HitTest(x, y).button == m_grabButton;
        m_grabbed->SetButtons(over ? m_grabButton : -1, over ? m_grabButton : -1);
        return;
    }
    case Grab::Menu:
        SetCursor("default");
        m_server.Menu()->Hover(x, y);
        m_menuArmed = m_menuArmed || std::abs(dx) > 3 || std::abs(dy) > 3;
        return;
    case Grab::None:
        break;
    }

    if (m_seat->drag) {
        wlr_scene_node_set_position(&m_server.LayerTree(Layer::DragIcon)->node, int(x), int(y));
        UpdateDragCursor();
    }

    // While a client holds a button down, it keeps getting the motion.
    if (m_seat->pointer_state.button_count > 0 && !m_seat->drag && m_pressedSurface && m_seat->pointer_state.focused_surface == m_pressedSurface
        && !m_server.ToplevelFor(m_pressedSurface)) {
        // Panels and menus do not move meanwhile.
        wlr_seat_pointer_notify_motion(m_seat, time, x - m_pressedX, y - m_pressedY);
        return;
    }
    if (m_seat->pointer_state.button_count > 0 && !m_seat->drag && m_seat->pointer_state.focused_surface) {
        auto const* tree = static_cast<wlr_scene_tree*>(wlr_surface_get_root_surface(m_seat->pointer_state.focused_surface)->data);
        if (auto* toplevel = m_server.ToplevelFor(m_seat->pointer_state.focused_surface); tree && toplevel) {
            auto const target = TargetAt(x, y);
            if (target.surface != m_seat->pointer_state.focused_surface) {
                auto const geometry = toplevel->SurfaceGeometry();
                wlr_seat_pointer_notify_motion(m_seat, time, x - toplevel->X() + geometry.x, y - toplevel->Y() + geometry.y);
                return;
            }
        }
    }

    if (m_tablets->IsInProgram())
        return;
    if (m_server.Lock().IsLocked())
        m_server.Lock().PointerMoved(x, y);
    auto const target = TargetAt(x, y);
    auto* toplevel = dynamic_cast<Toplevel*>(target.owner);
    if (target.surface) {
        HoverFrame(nullptr, {});
        // Xwayland only knows where the pointer is after a motion, and would send
        // a click elsewhere before. But wlroots leaves out a motion to the place
        // where the pointer entered, so that is a little beside it.
        static constexpr double nearby = 1.0 / 128;
        bool const isNew = m_seat->pointer_state.focused_surface != target.surface;
        // Programs round this, and on the last row that is one beyond their window.
        auto const& size = target.surface->current;
        double const atX = target.x < size.width ? std::min(target.x, size.width - 0.51) : target.x;
        double const atY = target.y < size.height ? std::min(target.y, size.height - 0.51) : target.y;
        wlr_seat_pointer_notify_enter(m_seat, target.surface, atX + (isNew ? nearby : 0) * (atX + nearby < size.width - 0.5 ? 1 : -1), atY);
        wlr_seat_pointer_notify_motion(m_seat, time, atX, atY);
        return;
    }
    wlr_seat_pointer_notify_clear_focus(m_seat);
    auto const hit = toplevel ? toplevel->HitTest(x, y) : Frame::Hit {};
    HoverFrame(toplevel, hit);
    if (!m_seat->drag)
        SetCursor(toplevel && IsInHanging(*toplevel) ? "wait" : CursorForEdges(hit.edges));
}

void Input::StartXConfinement(char const* display)
{
    m_xConfinement = std::make_unique<XConfinement>(wl_display_get_event_loop(m_server.Display()), display, [this] {
        double x = 0;
        double y = 0;
        // X has put its own pointer there already, so the window needs no event.
        if (Confine(x, y) && (x != 0 || y != 0)) {
            wlr_cursor_warp(m_cursor, nullptr, m_cursor->x + x, m_cursor->y + y);
            wlr_seat_pointer_warp(m_seat, m_seat->pointer_state.sx + x, m_seat->pointer_state.sy + y);
            m_textCursor.Update();
        }
    });
}

// Where a program of X11 keeps the pointer, it goes no further. True if one does.
bool Input::Confine(double& dx, double& dy)
{
    auto const* surface = m_seat->pointer_state.focused_surface;
    auto const* window = m_xConfinement && m_xConfinement->Area() && m_grab == Grab::None && !m_seat->drag && surface ? wlr_xwayland_surface_try_from_wlr_surface(m_seat->pointer_state.focused_surface) : nullptr;
    if (!window)
        return false;
    auto const& area = *m_xConfinement->Area();
    double const x = window->x + m_seat->pointer_state.sx;
    double const y = window->y + m_seat->pointer_state.sy;
    auto const within = [](double value, int from, int size) { return std::clamp(value, double(from), double(from + std::max(size, 1) - 1)); };
    dx = within(x + dx, area.x, area.width) - x;
    dy = within(y + dy, area.y, area.height) - y;
    m_isPutBack = true;
    m_xConfinement->Hurry();
    return true;
}

void Input::ButtonEvent(wlr_pointer_button_event const& original)
{
    m_server.NotifyActivity();
    m_isPutBack = false;
    // For all devices, also those that libinput does not know. A button that is
    // down must be released as the same one.
    if (m_buttonsDown.empty())
        m_swapped = m_leftHanded;
    if (original.state == WL_POINTER_BUTTON_STATE_PRESSED)
        m_buttonsDown.insert(original.button);
    else
        m_buttonsDown.erase(original.button);
    auto event = original;
    if (m_swapped && (event.button == BTN_LEFT || event.button == BTN_RIGHT))
        event.button = event.button == BTN_LEFT ? BTN_RIGHT : BTN_LEFT;
    if (FollowClickLock(event))
        return;
    if (event.state == WL_POINTER_BUTTON_STATE_PRESSED)
        Pressed(event);
    else
        Released(event);
}

bool Input::FollowClickLock(wlr_pointer_button_event const& event)
{
    // Games that hold the pointer know nothing of it.
    if (event.button != BTN_LEFT || (!m_isLockedDown && (m_lockTime == 0 || m_constraint)))
        return false;
    bool const isDown = event.state == WL_POINTER_BUTTON_STATE_PRESSED;
    if (m_isLockedDown) {
        // The click that ends it: only its end counts.
        if (!isDown)
            m_isLockedDown = false;
        return isDown;
    }
    if (isDown) {
        m_lockFrom = event.time_msec;
        m_lockX = m_cursor->x;
        m_lockY = m_cursor->y;
        return false;
    }
    bool const hasMoved = std::abs(m_cursor->x - m_lockX) > 4 || std::abs(m_cursor->y - m_lockY) > 4;
    m_isLockedDown = !hasMoved && event.time_msec - m_lockFrom >= m_lockTime;
    return m_isLockedDown;
}

void Input::Pressed(wlr_pointer_button_event const& event)
{
    m_superAlone = false;
    if (m_server.ChooseInCycle(m_cursor->x, m_cursor->y)) {
        m_swallowedButton = event.button;
        return;
    }
    if (m_grab == Grab::Menu) {
        if (m_server.Menu()->Contains(m_cursor->x, m_cursor->y))
            m_menuArmed = true;
        else
            EndGrab();
        return;
    }
    if (m_grab != Grab::None)
        return;

    auto const target = TargetAt(m_cursor->x, m_cursor->y);
    auto* toplevel = dynamic_cast<Toplevel*>(target.owner);
    auto* layer = dynamic_cast<LayerSurface*>(target.owner);

    auto const* keyboard = wlr_seat_get_keyboard(m_seat);
    auto const modifiers = keyboard ? wlr_keyboard_get_modifiers(const_cast<wlr_keyboard*>(keyboard)) : 0;
    if (toplevel && (modifiers & WLR_MODIFIER_LOGO) && toplevel->GetPlacement() != Toplevel::Placement::Fullscreen) {
        m_server.Focus(toplevel);
        if (event.button == BTN_LEFT) {
            BeginMove(*toplevel);
            return;
        }
        if (event.button == BTN_RIGHT) {
            // The nearest corner follows the pointer.
            auto const box = toplevel->Geometry();
            BeginResize(*toplevel, (m_cursor->x < box.x + box.width / 2 ? WLR_EDGE_LEFT : WLR_EDGE_RIGHT)
                    | std::uint32_t(m_cursor->y < box.y + box.height / 2 ? WLR_EDGE_TOP : WLR_EDGE_BOTTOM));
            return;
        }
    }

    // Only compared, never used: it may be gone later.
    m_pressedSurface = target.surface;
    m_pressedX = m_cursor->x - target.x;
    m_pressedY = m_cursor->y - target.y;
    // First the click: outside of an open popup it closes that, which must
    // happen before the keyboard focus can move.
    wlr_seat_pointer_notify_button(m_seat, event.time_msec, event.button, event.state);
    if (layer) {
        // The desktop is like a window of its own, unlike a panel.
        if (layer->Handle()->current.layer <= ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM)
            m_server.Focus(nullptr);
        if (layer->WantsKeyboard())
            m_server.FocusLayer(layer);
        return;
    }
    if (!toplevel) {
        // An X11 menu is no window, and must not take the focus from its own.
        if (!target.surface)
            m_server.Focus(nullptr);
        return;
    }
    m_server.Focus(toplevel);
    toplevel->Touched();
    auto const hit = target.surface ? Frame::Hit {} : toplevel->HitTest(m_cursor->x, m_cursor->y);
    if (target.surface || IsInHanging(*toplevel))
        toplevel->Clicked();
    if (!target.surface)
        PressedOnFrame(*toplevel, hit, event);
}

// Whether the pointer is above what is in the window of a program that doesn't respond.
// Nothing of that can be used, unlike the frame.
bool Input::IsInHanging(Toplevel const& toplevel) const
{
    auto const box = toplevel.Geometry();
    return toplevel.Hangs() && m_cursor->x >= box.x && m_cursor->x < box.x + box.width && m_cursor->y >= box.y && m_cursor->y < box.y + box.height;
}

void Input::PressedOnFrame(Toplevel& toplevel, Frame::Hit const& hit, wlr_pointer_button_event const& event)
{
    using Part = Frame::Hit::Part;
    bool const doubleClick = m_lastClicked == &toplevel && event.time_msec - m_lastClickTime <= m_doubleClickTime;
    m_lastClicked = nullptr;
    int const menuX = int(m_cursor->x);
    int const menuY = int(m_cursor->y);

    if (event.button == BTN_RIGHT && (hit.part == Part::Title || hit.part == Part::Icon)) {
        m_server.ShowWindowMenu(toplevel, menuX, menuY);
        return;
    }
    if (event.button != BTN_LEFT)
        return;

    switch (hit.part) {
    case Part::Button:
        m_grab = Grab::TitleButton;
        m_grabbed = &toplevel;
        m_grabButton = hit.button;
        toplevel.SetButtons(hit.button, hit.button);
        m_tip->Hide();
        break;
    case Part::Icon:
        if (doubleClick) {
            toplevel.AskToClose();
            break;
        }
        m_server.ShowWindowMenu(toplevel, toplevel.X(), toplevel.Y());
        break;
    case Part::Title:
        if (doubleClick) {
            if (toplevel.CanMaximize())
                toplevel.ToggleMaximized();
            break;
        }
        m_lastClicked = &toplevel;
        m_lastClickTime = event.time_msec;
        BeginMove(toplevel);
        break;
    case Part::Edge:
        BeginResize(toplevel, hit.edges);
        break;
    case Part::None:
        break;
    }
}

void Input::Released(wlr_pointer_button_event const& event)
{
    if (event.button == m_swallowedButton) {
        m_swallowedButton = 0;
        return;
    }
    switch (m_grab) {
    case Grab::None:
        wlr_seat_pointer_notify_button(m_seat, event.time_msec, event.button, event.state);
        if (m_seat->pointer_state.button_count == 0)
            Motion(event.time_msec);
        return;
    case Grab::Menu: {
        // The click that opened the menu ends without picking anything.
        if (!m_menuArmed) {
            m_menuArmed = true;
            return;
        }
        auto const action = m_server.Menu()->SelectedAction();
        if (!action)
            return;
        m_server.CloseMenu(true);
        EndGrab();
        action();
        return;
    }
    case Grab::TitleButton: {
        auto* toplevel = m_grabbed;
        int const button = m_grabButton;
        bool const over = toplevel->HitTest(m_cursor->x, m_cursor->y).button == button;
        EndGrab();
        if (!over)
            return;
        switch (Frame::Button(button)) {
        case Frame::Button::Close:
            toplevel->AskToClose();
            break;
        case Frame::Button::Maximize:
            toplevel->ToggleMaximized();
            break;
        case Frame::Button::Minimize:
            toplevel->SetMinimized(true);
            break;
        }
        return;
    }
    case Grab::Move: {
        auto* toplevel = m_grabbed;
        auto const placement = m_server.SnapsWindows() ? PlacementAtEdge() : std::nullopt;
        if (placement && m_grabFraction < 0)
            toplevel->MoveTo(m_grabBox.x, m_grabBox.y); // where it returns to
        EndGrab();
        if (placement)
            toplevel->SetPlacement(*placement);
        return;
    }
    case Grab::Resize: {
        auto* toplevel = m_grabbed;
        auto const edges = m_grabEdges;
        EndGrab();
        // From one end of the screen to the other, once one of both is there
        auto const* output = m_server.OutputUnderCursor();
        if (!output || !m_server.SnapsWindows() || (edges != WLR_EDGE_TOP && edges != WLR_EDGE_BOTTOM))
            return;
        auto const area = output->UsableArea();
        if (edges == WLR_EDGE_TOP ? m_cursor->y > area.y : m_cursor->y < area.y + area.height - 1)
            return;
        auto const frame = toplevel->FrameBox();
        toplevel->PlaceFrame({ frame.x, area.y, frame.width, area.height });
        return;
    }
    }
}

std::optional<Toplevel::Placement> Input::PlacementAtEdge() const
{
    auto const* output = m_server.OutputUnderCursor();
    if (!output || !m_grabbed || !m_grabbed->CanMaximize() || !m_grabbed->IsResizable())
        return {};
    // Not between two screens, where the pointer goes on
    auto const area = output->Area();
    double const x = m_cursor->x;
    double const y = m_cursor->y;
    auto const isEnd = [&](double atX, double atY) { return !m_server.OutputAt(atX, atY); };
    if (y < area.y + 1 && isEnd(x, area.y - 2))
        return Toplevel::Placement::Maximized;
    if (x < area.x + 1 && isEnd(area.x - 2, y))
        return Toplevel::Placement::LeftHalf;
    if (x >= area.x + area.width - 1 && isEnd(area.x + area.width + 1, y))
        return Toplevel::Placement::RightHalf;
    return {};
}

// To and fro three times within a second hides all other windows, and the same again
// brings them back.
void Input::WatchShaking()
{
    static constexpr double least = 24; // pixels that count as a turn
    static constexpr std::uint32_t within = 1000;
    static constexpr std::size_t turns = 4;
    if (m_isShaken)
        return;
    double const moved = m_cursor->x - m_turnX;
    int const direction = moved > 0 ? 1 : -1;
    if (direction == m_turnDirection) {
        m_turnX = m_cursor->x; // further in the same direction
        return;
    }
    if (std::abs(moved) < least)
        return;
    timespec time {};
    clock_gettime(CLOCK_MONOTONIC, &time);
    auto const now = std::uint32_t(time.tv_sec * 1000 + time.tv_nsec / 1000000);
    m_turnX = m_cursor->x;
    m_turnDirection = direction;
    m_turns.push_back(now);
    while (now - m_turns.front() > within)
        m_turns.pop_front();
    if (m_turns.size() < turns)
        return;
    m_turns.clear();
    m_isShaken = true;
    m_server.HideOthers(*m_grabbed);
}

// Programs take a moment to shrink, some of them long. Until then and after, the
// titlebar stays under the pointer.
void Input::HoldPulledLoose()
{
    int const x = int(m_cursor->x - m_grabFraction * m_grabbed->Geometry().width);
    int const y = m_grabBox.y + int(m_cursor->y - m_grabY);
    if (x != m_grabbed->X() || y != m_grabbed->Y())
        m_grabbed->MoveTo(x, y);
}

void Input::MovedWindowCommitted(Toplevel const& toplevel)
{
    if (m_grab == Grab::Move && m_grabbed == &toplevel && m_grabFraction >= 0)
        HoldPulledLoose();
}

void Input::BeginMove(Toplevel& toplevel)
{
    if (toplevel.GetPlacement() == Toplevel::Placement::Fullscreen)
        return;
    wlr_seat_pointer_notify_clear_focus(m_seat);
    m_grab = Grab::Move;
    m_grabbed = &toplevel;
    m_grabX = m_cursor->x;
    m_grabY = m_cursor->y;
    m_grabBox = toplevel.Geometry();
    m_grabFraction = -1;
    m_turns.clear();
    m_turnX = m_cursor->x;
    m_turnDirection = 0;
    m_isShaken = false;
    toplevel.BeginMove();
    SetCursor("default"); // Windows only changes it for "Move" in the menu
}

void Input::BeginResize(Toplevel& toplevel, std::uint32_t edges)
{
    auto const placement = toplevel.GetPlacement();
    if (!edges || placement == Toplevel::Placement::Maximized || placement == Toplevel::Placement::Fullscreen)
        return;
    wlr_seat_pointer_notify_clear_focus(m_seat);
    m_grab = Grab::Resize;
    m_grabbed = &toplevel;
    m_grabX = m_cursor->x;
    m_grabY = m_cursor->y;
    m_grabBox = toplevel.Geometry();
    m_grabEdges = edges;
    toplevel.BeginResize(edges);
    SetCursor(CursorForEdges(edges));
}

bool Input::ClientHoldsPointer(Toplevel const& toplevel) const
{
    auto* focused = m_seat->pointer_state.focused_surface;
    return m_grab == Grab::None && m_seat->pointer_state.button_count > 0 && focused
        && wlr_surface_get_root_surface(focused) == toplevel.Surface();
}

// The button is down in the client, which will not see the release.
static void ReleaseButtons(wlr_seat* seat)
{
    wlr_seat_pointer_notify_clear_focus(seat);
    seat->pointer_state.button_count = 0;
}

void Input::MovePointerTo(double x, double y)
{
    wlr_cursor_warp(m_cursor, nullptr, x, y);
    Refresh();
}

void Input::MoveWithPointer(Toplevel& toplevel)
{
    if (m_grab != Grab::None || !toplevel.IsMapped())
        return;
    m_server.Focus(&toplevel);
    // Hold it by its titlebar.
    auto const box = toplevel.Geometry();
    wlr_cursor_warp(m_cursor, nullptr, box.x + box.width / 2, box.y - 10);
    BeginMove(toplevel);
}

void Input::CancelEverything()
{
    m_server.Shell().ReleaseGrabbedKeys();
    EndGrab();
    m_server.EndCycle(false);
    m_superAlone = false;
    HoverFrame(nullptr, {});
    if (wlr_seat_pointer_has_grab(m_seat))
        wlr_seat_pointer_end_grab(m_seat); // also ends dragging
    if (wlr_seat_keyboard_has_grab(m_seat))
        wlr_seat_keyboard_end_grab(m_seat);
    ReleaseButtons(m_seat);
    m_tablets->Cancel();
}

void Input::ClientRequestedMove(Toplevel& toplevel)
{
    if (m_tablets->IsDownIn(toplevel)) {
        m_tablets->HandOver(false);
        BeginMove(toplevel);
        return;
    }
    if (!ClientHoldsPointer(toplevel))
        return;
    ReleaseButtons(m_seat);
    BeginMove(toplevel);
}

void Input::ClientRequestedResize(Toplevel& toplevel, std::uint32_t edges)
{
    if (m_tablets->IsDownIn(toplevel)) {
        m_tablets->HandOver(false);
        BeginResize(toplevel, edges);
        return;
    }
    if (!ClientHoldsPointer(toplevel))
        return;
    ReleaseButtons(m_seat);
    BeginResize(toplevel, edges);
}

void Input::EndGrab()
{
    auto const grab = m_grab;
    auto* toplevel = m_grabbed;
    m_grab = Grab::None;
    m_grabbed = nullptr;
    m_server.Snap().Clear();
    if (grab == Grab::Menu)
        m_server.CloseMenu();
    if (toplevel) {
        toplevel->SetButtons(-1, -1);
        toplevel->EndGrab();
    }
    if (grab != Grab::None)
        Refresh();
}

void Input::Forget(Toplevel* toplevel)
{
    if (m_hovered == toplevel) {
        m_hovered = nullptr;
        m_tip->Hover(nullptr, -1);
    }
    if (m_lastClicked == toplevel)
        m_lastClicked = nullptr;
    if (m_grabbed == toplevel) {
        m_grab = Grab::None;
        m_grabbed = nullptr;
    }
}

void Input::MenuOpened()
{
    wlr_seat_pointer_notify_clear_focus(m_seat);
    HoverFrame(nullptr, {});
    m_grab = Grab::Menu;
    m_grabbed = nullptr;
    m_grabX = m_cursor->x;
    m_grabY = m_cursor->y;
    // Without a held button, the next release already belongs to the menu.
    m_menuArmed = false;
    SetCursor("default");
}

void Input::MenuClosed()
{
    if (m_grab == Grab::Menu)
        m_grab = Grab::None;
}

}
