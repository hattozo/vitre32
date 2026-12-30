// SPDX-License-Identifier: BSD-2-Clause
// The only place that includes wlroots. Its headers are C and use names and
// syntax that C++ rejects, so those are renamed while they are read. Everything
// they include from elsewhere must come first, to stay unaffected.
#pragma once

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include <drm_fourcc.h>
#include <libinput.h>
#include <libudev.h>
#include <pixman.h>
#include <wayland-protocols/pointer-constraints-unstable-v1-enum.h>
#include <wayland-protocols/tablet-v2-enum.h>
#include <wayland-protocols/ext-image-copy-capture-v1-enum.h>
#include <wayland-server.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <xcb/xcb.h>
#include <xcb/xcb_ewmh.h>
#include <xcb/xcb_icccm.h>
#include <xkbcommon/xkbcommon.h>

#pragma GCC diagnostic push
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wkeyword-macro"
#endif
#define static
#define class class_
#define delete delete_
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-protocol.h"
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_tablet_pad.h>
#include <wlr/interfaces/wlr_tablet_tool.h>
#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_switch.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_tablet_pad.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_system_bell_v1.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>
#include <wlr/config.h>
#ifndef WLR_HAS_XWAYLAND
#error "wlr/config.h should say whether there is Xwayland support"
#endif
#if WLR_HAS_XWAYLAND
#include <wlr/xwayland.h>
#include <wlr/xwayland/shell.h>
#endif
#undef static
#undef class
#undef delete
#undef namespace
#pragma GCC diagnostic pop
}

namespace Vitre {

// A listener that disconnects itself when it goes away.
class WlListener {
public:
    WlListener() = default;
    ~WlListener() { Disconnect(); }
    WlListener(WlListener const&) = delete;
    WlListener& operator=(WlListener const&) = delete;

    void Connect(wl_signal& signal, std::function<void(void*)> callback)
    {
        Disconnect();
        m_callback = std::move(callback);
        m_raw.listener.notify = [](wl_listener* listener, void* data) {
            // A copy, because the callback may destroy this object.
            auto const callback = reinterpret_cast<Raw*>(listener)->self->m_callback;
            callback(data);
        };
        m_raw.self = this;
        wl_signal_add(&signal, &m_raw.listener);
        m_connected = true;
    }

    void Disconnect()
    {
        if (m_connected)
            wl_list_remove(&m_raw.listener.link);
        m_connected = false;
    }

private:
    struct Raw {
        wl_listener listener; // must be first
        WlListener* self;
    };
    Raw m_raw {};
    std::function<void(void*)> m_callback;
    bool m_connected { false };
};

// Something in the scene that input can hit. Scene nodes point to it through
// their `data`, which nothing else may use.
class SceneOwner {
public:
    virtual ~SceneOwner() = default;
};

}
