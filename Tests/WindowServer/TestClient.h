// SPDX-License-Identifier: BSD-2-Clause
// A small Wayland client that can open windows, fake input and take
// screenshots.
#pragma once

#include "VitreShellV1-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "cursor-shape-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#pragma GCC diagnostic push
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wkeyword-macro"
#endif
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#pragma GCC diagnostic pop

#include <wayland-client.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <optional>
#include <utility>
#include <vector>
#include <xkbcommon/xkbcommon.h>

namespace Vitre::Test {

// Shared memory with a file descriptor, on any platform.
inline int CreateSharedFile(std::size_t size)
{
    std::string path = std::string(std::getenv("XDG_RUNTIME_DIR")) + "/vitre32-test-XXXXXX";
    int const fd = ::mkstemp(path.data());
    if (fd < 0 || ::ftruncate(fd, off_t(size)) != 0)
        std::abort();
    ::unlink(path.c_str());
    return fd;
}

struct Buffer {
    int width;
    int height;
    std::size_t size;
    std::uint32_t* pixels;
    wl_buffer* buffer;
    std::uint32_t format;

    Buffer(wl_shm* shm, int w, int h, std::uint32_t f)
        : width(w)
        , height(h)
        , size(std::size_t(w) * std::size_t(h) * 4)
        , format(f)
    {
        int const fd = CreateSharedFile(size);
        pixels = static_cast<std::uint32_t*>(::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
        auto* pool = wl_shm_create_pool(shm, fd, int(size));
        buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * (f == WL_SHM_FORMAT_BGR888 ? 3 : 4), f);
        wl_shm_pool_destroy(pool);
        ::close(fd);
    }
    ~Buffer()
    {
        wl_buffer_destroy(buffer);
        ::munmap(pixels, size);
    }
    Buffer(Buffer const&) = delete;
    Buffer& operator=(Buffer const&) = delete;

    // Graphics drivers prefer other formats than software rendering does.
    void Normalize()
    {
        auto const* bytes = reinterpret_cast<unsigned char const*>(pixels);
        if (format == WL_SHM_FORMAT_BGR888) {
            for (std::size_t i = std::size_t(width) * std::size_t(height); i-- > 0;)
                pixels[i] = std::uint32_t(bytes[3 * i] << 16 | bytes[3 * i + 1] << 8 | bytes[3 * i + 2]);
        } else if (format == WL_SHM_FORMAT_XBGR8888 || format == WL_SHM_FORMAT_ABGR8888) {
            for (std::size_t i = 0; i < std::size_t(width) * std::size_t(height); ++i)
                pixels[i] = (pixels[i] & 0xff00ff00) | (pixels[i] & 0xff) << 16 | (pixels[i] >> 16 & 0xff);
        }
    }

    std::uint32_t At(int x, int y) const { return pixels[y * width + x] & 0xffffff; }
};

struct ForeignToplevel {
    zwlr_foreign_toplevel_handle_v1* handle;
    std::string title;
    std::vector<std::uint32_t> states;
    bool closed { false };
    bool Has(std::uint32_t state) const { return std::find(states.begin(), states.end(), state) != states.end(); }
};

struct Client {
    wl_display* display;
    wl_registry* registry;
    wl_compositor* compositor { nullptr };
    wl_shm* shm { nullptr };
    wl_seat* seat { nullptr };
    wl_output* output { nullptr };
    int outputsSkipped { 0 };
    wl_data_device_manager* dataManager { nullptr };
    xdg_wm_base* wmBase { nullptr };
    zxdg_decoration_manager_v1* decorations { nullptr };
    zwlr_layer_shell_v1* layerShell { nullptr };
    zwlr_foreign_toplevel_manager_v1* foreignManager { nullptr };
    zwlr_screencopy_manager_v1* screencopy { nullptr };
    zwlr_virtual_pointer_manager_v1* pointerManager { nullptr };
    zwp_virtual_keyboard_manager_v1* keyboardManager { nullptr };
    zwp_pointer_constraints_v1* constraints { nullptr };
    zwp_relative_pointer_manager_v1* relativeManager { nullptr };
    wp_cursor_shape_manager_v1* cursorShapes { nullptr };
    vitre_shell_v1* shell { nullptr };
    zwp_idle_inhibit_manager_v1* idleInhibit { nullptr };

    zwlr_virtual_pointer_v1* pointer { nullptr };
    zwp_virtual_keyboard_v1* keyboard { nullptr };
    xkb_state* xkb { nullptr };
    std::uint32_t time { 1000 };

    std::vector<std::unique_ptr<ForeignToplevel>> foreign;
    int workspaceCount { -1 };
    int workspace { -1 };
    int themeChanges { 0 };
    int menuRequests { 0 };
    int lastShortcut { -1 }; // of Super with another key
    std::uint32_t effects { 0 };
    std::pair<int, int> lastPlace { -1, -1 }; // of one that opened at opensAt
    struct Area {
        int x, y, width, height;
    };
    std::vector<Area> areas; // of find_windows
    bool areasAreDone { false };
    static inline std::optional<std::pair<int, int>> opensAt; // for the next TestWindow
    int timesDark { 0 }; // after vitre_shell_v1_set_curtain()
    bool wantsAttention { false };
    int questions { 0 }; // about programs that hang
    std::pair<int, int> lastSize { 0, 0 }; // of vitre_shell_v1_get_toplevel_size()
    int lastProcess { -1 }; // of vitre_shell_v1_check_toplevel()
    bool lastResponding { true };

    // What the seat last reported.
    wl_surface* pointerSurface { nullptr };
    double pointerX { 0 };
    double pointerY { 0 };
    int clicks { 0 };
    wl_pointer* seatPointer { nullptr };
    std::uint32_t clickSerial { 0 };
    std::uint32_t enterSerial { 0 };
    wl_surface* keyboardSurface { nullptr };
    std::vector<std::uint32_t> keys;
    std::uint32_t latched { 0 }; // modifiers that nobody holds down

    Client()
        : display(wl_display_connect(nullptr))
    {
        if (!display) {
            std::cerr << "cannot connect to the compositor\n";
            std::exit(1);
        }
        registry = wl_display_get_registry(display);
        static wl_registry_listener const listener = {
            .global = [](void* data, wl_registry* r, std::uint32_t name, char const* interface, std::uint32_t version) {
                static_cast<Client*>(data)->Bind(r, name, interface, version);
            },
            .global_remove = [](void*, wl_registry*, std::uint32_t) {},
        };
        wl_registry_add_listener(registry, &listener, this);
        Sync();
        Sync();
    }

    ~Client()
    {
        if (xkb)
            xkb_state_unref(xkb);
        wl_display_disconnect(display);
    }
    Client(Client const&) = delete;
    Client& operator=(Client const&) = delete;

    void Bind(wl_registry* r, std::uint32_t name, std::string_view interface, std::uint32_t version)
    {
        auto const bind = [&]<typename T>(T*& target, wl_interface const& type, std::uint32_t wanted) {
            if (interface == type.name)
                target = static_cast<T*>(wl_registry_bind(r, name, &type, std::min(wanted, version)));
        };
        bind(compositor, wl_compositor_interface, 4);
        bind(shm, wl_shm_interface, 1);
        bind(seat, wl_seat_interface, 5);
        // The first one, or another for Screenshot.
        if (char const* const skip = std::getenv("VITRE_TEST_OUTPUT"); interface == wl_output_interface.name && !output && outputsSkipped++ == (skip ? std::atoi(skip) : 0))
            bind(output, wl_output_interface, 1);
        bind(dataManager, wl_data_device_manager_interface, 3);
        bind(wmBase, xdg_wm_base_interface, 5);
        bind(decorations, zxdg_decoration_manager_v1_interface, 1);
        bind(layerShell, zwlr_layer_shell_v1_interface, 4);
        bind(foreignManager, zwlr_foreign_toplevel_manager_v1_interface, 3);
        bind(screencopy, zwlr_screencopy_manager_v1_interface, 1);
        bind(constraints, zwp_pointer_constraints_v1_interface, 1);
        bind(cursorShapes, wp_cursor_shape_manager_v1_interface, 1);
        bind(relativeManager, zwp_relative_pointer_manager_v1_interface, 1);
        bind(pointerManager, zwlr_virtual_pointer_manager_v1_interface, 1);
        bind(keyboardManager, zwp_virtual_keyboard_manager_v1_interface, 1);
        bind(shell, vitre_shell_v1_interface, 22);
        bind(idleInhibit, zwp_idle_inhibit_manager_v1_interface, 1);

        if (interface == xdg_wm_base_interface.name) {
            static xdg_wm_base_listener const listener = {
                .ping = [](void*, xdg_wm_base* base, std::uint32_t serial) { xdg_wm_base_pong(base, serial); },
            };
            xdg_wm_base_add_listener(wmBase, &listener, this);
        } else if (interface == zwlr_foreign_toplevel_manager_v1_interface.name) {
            ListenToWindows();
        } else if (interface == vitre_shell_v1_interface.name) {
            static vitre_shell_v1_listener const listener = {
                .workspace_count = [](void* data, vitre_shell_v1*, std::uint32_t n) { static_cast<Client*>(data)->workspaceCount = int(n); },
                .current_workspace = [](void* data, vitre_shell_v1*, std::uint32_t n) { static_cast<Client*>(data)->workspace = int(n); },
                .theme_changed = [](void* data, vitre_shell_v1*) { ++static_cast<Client*>(data)->themeChanges; },
                .system_menu_requested = [](void* data, vitre_shell_v1*) { ++static_cast<Client*>(data)->menuRequests; },
                .volume_key = [](void*, vitre_shell_v1*, std::uint32_t) {},
                .lock_requested = [](void*, vitre_shell_v1*) {},
                .workspace_grid = [](void*, vitre_shell_v1*, std::uint32_t, std::uint32_t) {},
                .main_output = [](void*, vitre_shell_v1*, char const*) {},
                .screenshot_requested = [](void*, vitre_shell_v1*, std::uint32_t) {},
                .monitor = [](void*, vitre_shell_v1*, char const*, char const*, std::int32_t, std::int32_t) {},
                .monitor_mode = [](void*, vitre_shell_v1*, std::int32_t, std::int32_t, std::int32_t) {},
                .monitor_state = [](void*, vitre_shell_v1*, std::int32_t, std::int32_t, std::int32_t, wl_fixed_t, std::int32_t, std::int32_t) {},
                .monitors_done = [](void*, vitre_shell_v1*) {},
                .monitors_applied = [](void*, vitre_shell_v1*, std::uint32_t) {},
                .active_output = [](void*, vitre_shell_v1*, char const*) {},
                .toplevel_state = [](void*, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t) {},
                .grabbed_key = [](void*, vitre_shell_v1*, std::uint32_t, std::uint32_t, std::uint32_t) {},
                .shortcut_pressed = [](void* data, vitre_shell_v1*, std::uint32_t shortcut) { static_cast<Client*>(data)->lastShortcut = int(shortcut); },
                .logging_out = [](void*, vitre_shell_v1*) {},
                .toplevel_status = [](void* data, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t process, std::uint32_t responding) {
                    static_cast<Client*>(data)->lastProcess = int(process);
                    static_cast<Client*>(data)->lastResponding = responding;
                },
                .staying = [](void*, vitre_shell_v1*) {},
                .effects = [](void* data, vitre_shell_v1*, std::uint32_t effects) { static_cast<Client*>(data)->effects = effects; },
                .toplevel_size = [](void* data, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t width, std::uint32_t height) { static_cast<Client*>(data)->lastSize = { int(width), int(height) }; },
                .curtain_closed = [](void* data, vitre_shell_v1*) { ++static_cast<Client*>(data)->timesDark; },
                .toplevel_attention = [](void* data, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t wanted) { static_cast<Client*>(data)->wantsAttention = wanted; },
                .toplevel_hangs = [](void* data, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*) { ++static_cast<Client*>(data)->questions; },
                .toplevel_icon = [](void*, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t, std::uint32_t, std::uint32_t, std::int32_t file) { ::close(file); },
                .window_place = [](void* data, vitre_shell_v1*, wl_surface*, std::int32_t x, std::int32_t y) { static_cast<Client*>(data)->lastPlace = { x, y }; },
                .window_area = [](void* data, vitre_shell_v1*, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) { static_cast<Client*>(data)->areas.push_back({ x, y, width, height }); },
                .window_areas_done = [](void* data, vitre_shell_v1*) { static_cast<Client*>(data)->areasAreDone = true; },
            };
            vitre_shell_v1_add_listener(shell, &listener, this);
        }
    }

    void ListenToWindows()
    {
        static zwlr_foreign_toplevel_handle_v1_listener const handleListener = {
            .title = [](void* data, zwlr_foreign_toplevel_handle_v1*, char const* title) { static_cast<ForeignToplevel*>(data)->title = title; },
            .app_id = [](void*, zwlr_foreign_toplevel_handle_v1*, char const*) {},
            .output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
            .output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
            .state = [](void* data, zwlr_foreign_toplevel_handle_v1*, wl_array* array) {
                auto const* first = static_cast<std::uint32_t const*>(array->data);
                static_cast<ForeignToplevel*>(data)->states.assign(first, first + array->size / 4);
            },
            .done = [](void*, zwlr_foreign_toplevel_handle_v1*) {},
            .closed = [](void* data, zwlr_foreign_toplevel_handle_v1*) { static_cast<ForeignToplevel*>(data)->closed = true; },
            .parent = [](void*, zwlr_foreign_toplevel_handle_v1*, zwlr_foreign_toplevel_handle_v1*) {},
        };
        static zwlr_foreign_toplevel_manager_v1_listener const listener = {
            .toplevel = [](void* data, zwlr_foreign_toplevel_manager_v1*, zwlr_foreign_toplevel_handle_v1* handle) {
                auto& list = static_cast<Client*>(data)->foreign;
                list.push_back(std::make_unique<ForeignToplevel>(ForeignToplevel { handle, {}, {} }));
                zwlr_foreign_toplevel_handle_v1_add_listener(handle, &handleListener, list.back().get());
            },
            .finished = [](void*, zwlr_foreign_toplevel_manager_v1*) {},
        };
        zwlr_foreign_toplevel_manager_v1_add_listener(foreignManager, &listener, this);
    }

    ForeignToplevel* Window(std::string const& title)
    {
        for (auto const& window : foreign) {
            if (window->title == title && !window->closed)
                return window.get();
        }
        return nullptr;
    }

    void Sync()
    {
        if (wl_display_roundtrip(display) < 0) {
            std::cerr << "lost the connection to the compositor\n";
            std::exit(1);
        }
    }

    // Handles events until the condition holds, for at most 5 seconds.
    bool WaitFor(std::function<bool()> const& condition)
    {
        auto const end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (true) {
            Sync();
            if (condition())
                return true;
            if (std::chrono::steady_clock::now() > end)
                return false;
            ::usleep(5000);
        }
    }

    // Input

    void StartInput()
    {
        pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(pointerManager, seat);
        keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboardManager, seat);
        auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        xkb_rule_names const us { .rules = nullptr, .model = nullptr, .layout = "us", .variant = nullptr, .options = nullptr };
        auto* keymap = xkb_keymap_new_from_names(context, &us, XKB_KEYMAP_COMPILE_NO_FLAGS);
        xkb = xkb_state_new(keymap);
        auto* text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
        auto const size = std::strlen(text) + 1;
        int const fd = CreateSharedFile(size);
        if (::write(fd, text, size) != ssize_t(size))
            std::abort();
        zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, std::uint32_t(size));
        ::close(fd);
        std::free(text);
        xkb_keymap_unref(keymap);
        xkb_context_unref(context);
        Sync();

        static wl_pointer_listener const pointerListener = {
            .enter = [](void* data, wl_pointer*, std::uint32_t serial, wl_surface* surface, wl_fixed_t x, wl_fixed_t y) {
                auto* self = static_cast<Client*>(data);
                self->enterSerial = serial;
                self->pointerSurface = surface;
                self->pointerX = wl_fixed_to_double(x);
                self->pointerY = wl_fixed_to_double(y);
            },
            .leave = [](void* data, wl_pointer*, std::uint32_t, wl_surface*) { static_cast<Client*>(data)->pointerSurface = nullptr; },
            .motion = [](void* data, wl_pointer*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
                auto* self = static_cast<Client*>(data);
                self->pointerX = wl_fixed_to_double(x);
                self->pointerY = wl_fixed_to_double(y);
            },
            .button = [](void* data, wl_pointer*, std::uint32_t serial, std::uint32_t, std::uint32_t, std::uint32_t state) {
                static_cast<Client*>(data)->clicks += state == WL_POINTER_BUTTON_STATE_PRESSED;
                static_cast<Client*>(data)->clickSerial = serial;
            },
            .axis = [](void*, wl_pointer*, std::uint32_t, std::uint32_t, wl_fixed_t) {},
            .frame = [](void*, wl_pointer*) {},
            .axis_source = [](void*, wl_pointer*, std::uint32_t) {},
            .axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
            .axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {},
            .axis_value120 = nullptr,
            .axis_relative_direction = nullptr,
        };
        seatPointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(seatPointer, &pointerListener, this);
        static wl_keyboard_listener const keyboardListener = {
            .keymap = [](void*, wl_keyboard*, std::uint32_t, int fd, std::uint32_t) { ::close(fd); },
            .enter = [](void* data, wl_keyboard*, std::uint32_t, wl_surface* surface, wl_array*) { static_cast<Client*>(data)->keyboardSurface = surface; },
            .leave = [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) { static_cast<Client*>(data)->keyboardSurface = nullptr; },
            .key = [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t key, std::uint32_t state) {
                if (state == WL_KEYBOARD_KEY_STATE_PRESSED)
                    static_cast<Client*>(data)->keys.push_back(key);
            },
            .modifiers = [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t held, std::uint32_t, std::uint32_t) { static_cast<Client*>(data)->latched = held; },
            .repeat_info = [](void*, wl_keyboard*, std::int32_t, std::int32_t) {},
        };
        wl_keyboard_add_listener(wl_seat_get_keyboard(seat), &keyboardListener, this);
        Sync();
    }

    void MovePointer(int x, int y)
    {
        zwlr_virtual_pointer_v1_motion_absolute(pointer, time += 10, std::uint32_t(x), std::uint32_t(y), 1280, 720);
        zwlr_virtual_pointer_v1_frame(pointer);
        Sync();
    }
    // As a real mouse does, unlike the above.
    void MovePointerBy(double dx, double dy)
    {
        zwlr_virtual_pointer_v1_motion(pointer, time += 10, wl_fixed_from_double(dx), wl_fixed_from_double(dy));
        zwlr_virtual_pointer_v1_frame(pointer);
        Sync();
    }
    void Button(std::uint32_t button, bool down)
    {
        zwlr_virtual_pointer_v1_button(pointer, time += 10, button, down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
        zwlr_virtual_pointer_v1_frame(pointer);
        Sync();
    }
    void Click(int x, int y, std::uint32_t button)
    {
        time += 1000; // never a double click by accident
        MovePointer(x, y);
        Button(button, true);
        Button(button, false);
    }
    void Drag(int x0, int y0, int x1, int y1, std::uint32_t button)
    {
        time += 1000;
        MovePointer(x0, y0);
        Button(button, true);
        MovePointer((x0 + x1) / 2, (y0 + y1) / 2);
        MovePointer(x1, y1);
        Button(button, false);
    }
    void Key(std::uint32_t key, bool down)
    {
        zwp_virtual_keyboard_v1_key(keyboard, time += 10, key, down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
        xkb_state_update_key(xkb, key + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
        zwp_virtual_keyboard_v1_modifiers(keyboard, xkb_state_serialize_mods(xkb, XKB_STATE_MODS_DEPRESSED), 0, 0, 0);
        Sync();
    }
    // Leaves the modifiers to the compositor.
    void PlainKey(std::uint32_t key, bool down)
    {
        zwp_virtual_keyboard_v1_key(keyboard, time += 10, key, down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
        Sync();
    }
    // Holds all but the last key down while pressing that one.
    void Shortcut(std::vector<std::uint32_t> const& combination)
    {
        for (auto key : combination)
            Key(key, true);
        for (auto it = combination.rbegin(); it != combination.rend(); ++it)
            Key(*it, false);
    }

    std::unique_ptr<Buffer> Screenshot(bool withCursor = false)
    {
        struct State {
            Client* client;
            std::unique_ptr<Buffer> buffer;
            bool done { false };
            bool failed { false };
        } state { this, nullptr };
        static zwlr_screencopy_frame_v1_listener const listener = {
            .buffer = [](void* data, zwlr_screencopy_frame_v1* frame, std::uint32_t format, std::uint32_t w, std::uint32_t h, std::uint32_t) {
                auto* s = static_cast<State*>(data);
                s->buffer = std::make_unique<Buffer>(s->client->shm, int(w), int(h), format);
                zwlr_screencopy_frame_v1_copy(frame, s->buffer->buffer);
            },
            .flags = [](void*, zwlr_screencopy_frame_v1*, std::uint32_t) {},
            .ready = [](void* data, zwlr_screencopy_frame_v1*, std::uint32_t, std::uint32_t, std::uint32_t) {
                auto* st = static_cast<State*>(data);
                st->buffer->Normalize();
                st->done = true; },
            .failed = [](void* data, zwlr_screencopy_frame_v1*) { static_cast<State*>(data)->failed = true; },
            .damage = nullptr,
            .linux_dmabuf = nullptr,
            .buffer_done = nullptr,
        };
        auto* frame = zwlr_screencopy_manager_v1_capture_output(screencopy, withCursor, output);
        zwlr_screencopy_frame_v1_add_listener(frame, &listener, &state);
        WaitFor([&] { return state.done || state.failed; });
        zwlr_screencopy_frame_v1_destroy(frame);
        return state.done ? std::move(state.buffer) : std::make_unique<Buffer>(shm, 1280, 720, WL_SHM_FORMAT_XRGB8888);
    }
};

// A window filled with one color.
struct TestWindow {
    Client& client;
    std::uint32_t color;
    wl_surface* surface;
    xdg_surface* xdgSurface;
    xdg_toplevel* toplevel;
    zxdg_toplevel_decoration_v1* decoration { nullptr };
    std::vector<std::unique_ptr<Buffer>> buffers;
    int width;
    int height;
    int const defaultWidth;
    int const defaultHeight;
    int requestedWidth { 0 };
    int requestedHeight { 0 };
    int configures { 0 };
    bool closed { false };
    std::vector<std::uint32_t> states;
    std::uint32_t decorationMode { 0 };

    TestWindow(Client& c, std::string const& title, std::uint32_t fill, int w = 300, int h = 200, bool decorated = true)
        : client(c)
        , color(fill)
        , surface(wl_compositor_create_surface(c.compositor))
        , xdgSurface(xdg_wm_base_get_xdg_surface(c.wmBase, surface))
        , toplevel(xdg_surface_get_toplevel(xdgSurface))
        , width(w)
        , height(h)
        , defaultWidth(w)
        , defaultHeight(h)
    {
        static xdg_surface_listener const surfaceListener = {
            .configure = [](void* data, xdg_surface* s, std::uint32_t serial) {
                xdg_surface_ack_configure(s, serial);
                static_cast<TestWindow*>(data)->Configured();
            },
        };
        xdg_surface_add_listener(xdgSurface, &surfaceListener, this);
        static xdg_toplevel_listener const toplevelListener = {
            .configure = [](void* data, xdg_toplevel*, std::int32_t w, std::int32_t h, wl_array* array) {
                auto* self = static_cast<TestWindow*>(data);
                self->requestedWidth = w;
                self->requestedHeight = h;
                auto const* first = static_cast<std::uint32_t const*>(array->data);
                self->states.assign(first, first + array->size / 4);
            },
            .close = [](void* data, xdg_toplevel*) { static_cast<TestWindow*>(data)->closed = true; },
            .configure_bounds = [](void*, xdg_toplevel*, std::int32_t, std::int32_t) {},
            .wm_capabilities = [](void*, xdg_toplevel*, wl_array*) {},
        };
        xdg_toplevel_add_listener(toplevel, &toplevelListener, this);
        if (decorated) {
            decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(c.decorations, toplevel);
            static zxdg_toplevel_decoration_v1_listener const decorationListener = {
                .configure = [](void* data, zxdg_toplevel_decoration_v1*, std::uint32_t mode) { static_cast<TestWindow*>(data)->decorationMode = mode; },
            };
            zxdg_toplevel_decoration_v1_add_listener(decoration, &decorationListener, this);
        }
        xdg_toplevel_set_title(toplevel, title.c_str());
        if (auto const place = std::exchange(Client::opensAt, std::nullopt))
            vitre_shell_v1_follow_place(c.shell, surface, 1, place->first, place->second);
        wl_surface_commit(surface);
        client.WaitFor([this] { return configures > 0; });
        client.Sync();
        client.Sync();
    }

    ~TestWindow()
    {
        if (decoration)
            zxdg_toplevel_decoration_v1_destroy(decoration);
        xdg_toplevel_destroy(toplevel);
        xdg_surface_destroy(xdgSurface);
        wl_surface_destroy(surface);
        client.Sync();
    }
    TestWindow(TestWindow const&) = delete;
    TestWindow& operator=(TestWindow const&) = delete;

    void Configured()
    {
        ++configures;
        width = requestedWidth ? requestedWidth : defaultWidth;
        height = requestedHeight ? requestedHeight : defaultHeight;
        // Old buffers stay until the end, since the compositor may use them.
        buffers.push_back(std::make_unique<Buffer>(client.shm, width, height, WL_SHM_FORMAT_XRGB8888));
        std::fill_n(buffers.back()->pixels, width * height, color);
        wl_surface_attach(surface, buffers.back()->buffer, 0, 0);
        wl_surface_damage_buffer(surface, 0, 0, width, height);
        wl_surface_commit(surface);
    }

    bool Has(std::uint32_t state) const { return std::find(states.begin(), states.end(), state) != states.end(); }
};

// A layer surface filled with one color, along the bottom edge.
struct TestPanel {
    Client& client;
    wl_surface* surface;
    zwlr_layer_surface_v1* layer;
    std::unique_ptr<Buffer> buffer;
    int width { 0 };
    int height { 0 };

    TestPanel(Client& c, int panelHeight, std::uint32_t keyboard, std::uint32_t color, bool isTranslucent = false)
        : client(c)
        , surface(wl_compositor_create_surface(c.compositor))
        , layer(zwlr_layer_shell_v1_get_layer_surface(c.layerShell, surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "test"))
    {
        static zwlr_layer_surface_v1_listener const listener = {
            .configure = [](void* data, zwlr_layer_surface_v1* l, std::uint32_t serial, std::uint32_t w, std::uint32_t h) {
                zwlr_layer_surface_v1_ack_configure(l, serial);
                static_cast<TestPanel*>(data)->width = int(w);
                static_cast<TestPanel*>(data)->height = int(h);
            },
            .closed = [](void*, zwlr_layer_surface_v1*) {},
        };
        zwlr_layer_surface_v1_add_listener(layer, &listener, this);
        zwlr_layer_surface_v1_set_anchor(layer,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(layer, 0, std::uint32_t(panelHeight));
        zwlr_layer_surface_v1_set_exclusive_zone(layer, panelHeight);
        zwlr_layer_surface_v1_set_keyboard_interactivity(layer, keyboard);
        wl_surface_commit(surface);
        client.WaitFor([this] { return width > 0; });
        buffer = std::make_unique<Buffer>(client.shm, width, height, isTranslucent ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
        std::fill_n(buffer->pixels, width * height, color);
        wl_surface_attach(surface, buffer->buffer, 0, 0);
        wl_surface_damage_buffer(surface, 0, 0, width, height);
        wl_surface_commit(surface);
        client.Sync();
        client.Sync();
    }
    ~TestPanel()
    {
        zwlr_layer_surface_v1_destroy(layer);
        wl_surface_destroy(surface);
        client.Sync();
    }
    TestPanel(TestPanel const&) = delete;
    TestPanel& operator=(TestPanel const&) = delete;
};

}
