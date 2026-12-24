// SPDX-License-Identifier: BSD-2-Clause
#include "Input.h"

#include "LayerSurface.h"
#include "PopupMenu.h"
#include "Toplevel.h"

#include <LibSereneCore/ConfigFile.h>
#include <LibSereneCore/XdgPaths.h>

#include <algorithm>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace Serene {

static constexpr std::uint32_t s_doubleClickTime = 400; // milliseconds

Input::Input(Server& server)
    : m_server(server)
    , m_seat(wlr_seat_create(server.Display(), "seat0"))
    , m_cursor(wlr_cursor_create())
    , m_cursorTheme(wlr_xcursor_manager_create(nullptr, 24))
{
    wlr_cursor_attach_output_layout(m_cursor, server.OutputLayout());

    m_newInput.Connect(server.Backend()->events.new_input, [this](void* data) { AddDevice(static_cast<wlr_input_device*>(data)); });
    m_motion.Connect(m_cursor->events.motion, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_motion_event*>(data);
        wlr_cursor_move(m_cursor, &event->pointer->base, event->delta_x, event->delta_y);
        Motion(event->time_msec);
    });
    m_motionAbsolute.Connect(m_cursor->events.motion_absolute, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
        wlr_cursor_warp_absolute(m_cursor, &event->pointer->base, event->x, event->y);
        Motion(event->time_msec);
    });
    m_button.Connect(m_cursor->events.button, [this](void* data) { ButtonEvent(*static_cast<wlr_pointer_button_event*>(data)); });
    m_axis.Connect(m_cursor->events.axis, [this](void* data) {
        auto const* event = static_cast<wlr_pointer_axis_event*>(data);
        wlr_seat_pointer_notify_axis(m_seat, event->time_msec, event->orientation, event->delta,
            event->delta_discrete, event->source, event->relative_direction);
    });
    m_frame.Connect(m_cursor->events.frame, [this](void*) { wlr_seat_pointer_notify_frame(m_seat); });

    m_requestCursor.Connect(m_seat->events.request_set_cursor, [this](void* data) {
        auto const* event = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
        // Only the client under the pointer may, and not during a grab.
        if (m_grab != Grab::None || event->seat_client != m_seat->pointer_state.focused_client)
            return;
        m_cursorName.clear();
        wlr_cursor_set_surface(m_cursor, event->surface, event->hotspot_x, event->hotspot_y);
    });
    auto* shapes = wlr_cursor_shape_manager_v1_create(server.Display(), 1);
    m_requestCursorShape.Connect(shapes->events.request_set_shape, [this](void* data) {
        auto const* event = static_cast<wlr_cursor_shape_manager_v1_request_set_shape_event*>(data);
        if (m_grab != Grab::None || event->seat_client != m_seat->pointer_state.focused_client)
            return;
        m_cursorName.clear();
        wlr_cursor_set_xcursor(m_cursor, m_cursorTheme, wlr_cursor_shape_v1_name(event->shape));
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
        else
            wlr_data_source_destroy(event->drag->source);
    });
    m_startDrag.Connect(m_seat->events.start_drag, [this](void* data) {
        auto* drag = static_cast<wlr_drag*>(data);
        auto* tree = m_server.LayerTree(Layer::DragIcon);
        if (drag->icon)
            wlr_scene_drag_icon_create(tree, drag->icon);
        wlr_scene_node_set_position(&tree->node, int(m_cursor->x), int(m_cursor->y));
        m_dragDestroy.Connect(drag->events.destroy, [this](void*) {
            m_dragDestroy.Disconnect();
            Refresh();
        });
    });

    m_keyboardGrabEnd.Connect(m_seat->events.keyboard_grab_end, [this](void*) { m_server.PopupGrabEnded(); });

    // Always both: programs handle a keyboard that comes and goes badly.
    wlr_seat_set_capabilities(m_seat, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    SetCursor("default");
}

Input::~Input()
{
    m_keyboards.clear();
    // wlroots insists that nobody listens to a cursor that it destroys.
    for (auto* listener : { &m_motion, &m_motionAbsolute, &m_button, &m_axis, &m_frame })
        listener->Disconnect();
    wlr_xcursor_manager_destroy(m_cursorTheme);
    wlr_cursor_destroy(m_cursor);
}

void Input::EnableVirtualDevices()
{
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
    if (device->type != WLR_INPUT_DEVICE_POINTER)
        return;
    if (wlr_input_device_is_libinput(device)) {
        auto* libinput = wlr_libinput_get_device_handle(device);
        if (libinput_device_config_tap_get_finger_count(libinput) > 0)
            libinput_device_config_tap_set_enabled(libinput, LIBINPUT_CONFIG_TAP_ENABLED);
    }
    wlr_cursor_attach_input_device(m_cursor, device);
}

void Input::AddKeyboard(wlr_keyboard* keyboard)
{
    // A virtual keyboard brings its own keymap.
    if (!wlr_input_device_get_virtual_keyboard(&keyboard->base)) {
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
        wlr_keyboard_set_repeat_info(keyboard, 25, 600);
    }

    auto entry = std::make_unique<Keyboard>();
    auto* k = entry.get();
    k->keyboard = keyboard;
    k->key.Connect(keyboard->events.key, [this, k](void* data) { Key(*k, *static_cast<wlr_keyboard_key_event*>(data)); });
    k->modifiers.Connect(keyboard->events.modifiers, [this, k](void*) {
        wlr_seat_set_keyboard(m_seat, k->keyboard);
        wlr_seat_keyboard_notify_modifiers(m_seat, &k->keyboard->modifiers);
        if (!(wlr_keyboard_get_modifiers(k->keyboard) & WLR_MODIFIER_ALT))
            m_server.EndCycle();
    });
    k->destroy.Connect(keyboard->base.events.destroy, [this, k](void*) {
        std::erase_if(m_keyboards, [k](auto const& other) { return other.get() == k; });
    });
    m_keyboards.push_back(std::move(entry));
    wlr_seat_set_keyboard(m_seat, keyboard);
}

void Input::FocusKeyboard(wlr_surface* surface)
{
    if (!surface) {
        wlr_seat_keyboard_notify_clear_focus(m_seat);
        return;
    }
    auto const* keyboard = wlr_seat_get_keyboard(m_seat);
    wlr_seat_keyboard_notify_enter(m_seat, surface, keyboard ? keyboard->keycodes : nullptr,
        keyboard ? keyboard->num_keycodes : 0, keyboard ? &keyboard->modifiers : nullptr);
}

void Input::Key(Keyboard& keyboard, wlr_keyboard_key_event const& event)
{
    bool const isSuper = event.keycode == KEY_LEFTMETA || event.keycode == KEY_RIGHTMETA;
    bool const openMenu = isSuper && m_superAlone && event.state == WL_KEYBOARD_KEY_STATE_RELEASED;
    m_superAlone = isSuper && event.state == WL_KEYBOARD_KEY_STATE_PRESSED && m_grab == Grab::None;
    if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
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
        for (int i = 0; i < count && !handled; ++i)
            handled = HandleBinding(modifiers, typed[i]);
        for (int i = 0; i < plainCount && !handled; ++i)
            handled = HandleBinding(modifiers, plain[i]);
        if (handled) {
            keyboard.swallowed.insert(event.keycode);
            return;
        }
    }
    wlr_seat_set_keyboard(m_seat, keyboard.keyboard);
    wlr_seat_keyboard_notify_key(m_seat, event.time_msec, event.keycode, event.state);
    if (openMenu)
        m_server.RequestSystemMenu();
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
    if (m_server.Menu())
        return HandleMenuKey(key);

    static constexpr std::uint32_t relevant = WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO;
    modifiers &= relevant;
    bool const shift = modifiers & WLR_MODIFIER_SHIFT;
    auto const withoutShift = modifiers & ~std::uint32_t(WLR_MODIFIER_SHIFT);
    auto* window = m_server.FocusedToplevel();

    if (withoutShift == WLR_MODIFIER_ALT && key == XKB_KEY_Tab) {
        m_server.CycleFocus(shift ? -1 : 1);
        return true;
    }
    if (modifiers == WLR_MODIFIER_ALT && key == XKB_KEY_F4) {
        if (window)
            window->Close();
        return true;
    }
    if (withoutShift == (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
        if (key == XKB_KEY_BackSpace && !shift) {
            m_server.Quit();
            return true;
        }
        if (key == XKB_KEY_Left || key == XKB_KEY_Right) {
            int const count = m_server.WorkspaceCount();
            int const target = (m_server.CurrentWorkspace() + (key == XKB_KEY_Right ? 1 : count - 1)) % count;
            if (shift && window)
                window->SetWorkspace(target);
            m_server.SwitchWorkspace(target);
            if (shift && window)
                m_server.Focus(window);
            return true;
        }
    }
    if (modifiers == WLR_MODIFIER_LOGO && window) {
        using P = Toplevel::Placement;
        auto const toggle = [&](P placement) { window->SetPlacement(window->GetPlacement() == placement ? P::Floating : placement); };
        switch (key) {
        case XKB_KEY_Up:
            toggle(P::Maximized);
            return true;
        case XKB_KEY_Down:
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

void Input::SetCursor(char const* name)
{
    if (m_cursorName == name)
        return;
    m_cursorName = name;
    wlr_cursor_set_xcursor(m_cursor, m_cursorTheme, name);
}

void Input::HoverFrame(Toplevel* toplevel, Frame::Hit const& hit)
{
    if (m_hovered && m_hovered != toplevel)
        m_hovered->SetButtons(-1, -1);
    m_hovered = toplevel;
    if (toplevel)
        toplevel->SetButtons(hit.button, -1);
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

void Input::Motion(std::uint32_t time)
{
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
            auto const before = m_grabbed->Geometry();
            double const fraction = (m_grabX - before.x) / std::max(1, before.width);
            m_grabbed->SetPlacement(Toplevel::Placement::Floating);
            wlr_box const floating = m_grabbed->FloatingSize();
            m_grabBox = { int(m_grabX - fraction * floating.width), before.y, floating.width, floating.height };
        }
        m_grabbed->MoveTo(m_grabBox.x + dx, m_grabBox.y + dy);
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

    if (m_seat->drag)
        wlr_scene_node_set_position(&m_server.LayerTree(Layer::DragIcon)->node, int(x), int(y));

    // While a client holds a button down, it keeps getting the motion.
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

    auto const target = TargetAt(x, y);
    auto* toplevel = dynamic_cast<Toplevel*>(target.owner);
    if (target.surface) {
        HoverFrame(nullptr, {});
        wlr_seat_pointer_notify_enter(m_seat, target.surface, target.x, target.y);
        wlr_seat_pointer_notify_motion(m_seat, time, target.x, target.y);
        return;
    }
    wlr_seat_pointer_notify_clear_focus(m_seat);
    auto const hit = toplevel ? toplevel->HitTest(x, y) : Frame::Hit {};
    HoverFrame(toplevel, hit);
    SetCursor(CursorForEdges(hit.edges));
}

void Input::ButtonEvent(wlr_pointer_button_event const& event)
{
    if (event.state == WL_POINTER_BUTTON_STATE_PRESSED)
        Pressed(event);
    else
        Released(event);
}

void Input::Pressed(wlr_pointer_button_event const& event)
{
    m_server.EndCycle();
    m_superAlone = false;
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
    if (!target.surface)
        PressedOnFrame(*toplevel, toplevel->HitTest(m_cursor->x, m_cursor->y), event);
}

void Input::PressedOnFrame(Toplevel& toplevel, Frame::Hit const& hit, wlr_pointer_button_event const& event)
{
    using Part = Frame::Hit::Part;
    bool const doubleClick = m_lastClicked == &toplevel && event.time_msec - m_lastClickTime < s_doubleClickTime;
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
        break;
    case Part::Icon:
        if (doubleClick) {
            toplevel.Close();
            break;
        }
        m_server.ShowWindowMenu(toplevel, toplevel.X(), toplevel.Y());
        break;
    case Part::Title:
        if (doubleClick) {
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
            toplevel->Close();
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
    case Grab::Move:
    case Grab::Resize:
        EndGrab();
        return;
    }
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
    toplevel.BeginMove();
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

void Input::ClientRequestedMove(Toplevel& toplevel)
{
    if (!ClientHoldsPointer(toplevel))
        return;
    ReleaseButtons(m_seat);
    BeginMove(toplevel);
}

void Input::ClientRequestedResize(Toplevel& toplevel, std::uint32_t edges)
{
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
    if (m_hovered == toplevel)
        m_hovered = nullptr;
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
