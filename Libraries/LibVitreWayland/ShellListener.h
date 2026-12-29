// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <unistd.h>

#include "Protocols.h"

namespace Vitre {

// Each event of vitre_shell_v1 needs a handler, but most users only care
// about one or two.
inline vitre_shell_v1_listener EmptyShellListener()
{
    using Shell = vitre_shell_v1;
    return {
        .workspace_count = [](void*, Shell*, std::uint32_t) {},
        .current_workspace = [](void*, Shell*, std::uint32_t) {},
        .theme_changed = [](void*, Shell*) {},
        .system_menu_requested = [](void*, Shell*) {},
        .volume_key = [](void*, Shell*, std::uint32_t) {},
        .lock_requested = [](void*, Shell*) {},
        .workspace_grid = [](void*, Shell*, std::uint32_t, std::uint32_t) {},
        .main_output = [](void*, Shell*, char const*) {},
        .screenshot_requested = [](void*, Shell*, std::uint32_t) {},
        .monitor = [](void*, Shell*, char const*, char const*, std::int32_t, std::int32_t) {},
        .monitor_mode = [](void*, Shell*, std::int32_t, std::int32_t, std::int32_t) {},
        .monitor_state = [](void*, Shell*, std::int32_t, std::int32_t, std::int32_t, wl_fixed_t, std::int32_t, std::int32_t) {},
        .monitors_done = [](void*, Shell*) {},
        .monitors_applied = [](void*, Shell*, std::uint32_t) {},
        .active_output = [](void*, Shell*, char const*) {},
        .toplevel_state = [](void*, Shell*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t) {},
        .grabbed_key = [](void*, Shell*, std::uint32_t, std::uint32_t, std::uint32_t) {},
        .shortcut_pressed = [](void*, Shell*, std::uint32_t) {},
        .logging_out = [](void*, Shell*) {},
        .toplevel_status = [](void*, Shell*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t, std::uint32_t) {},
        .staying = [](void*, Shell*) {},
        .effects = [](void*, Shell*, std::uint32_t) {},
        .toplevel_size = [](void*, Shell*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t, std::uint32_t) {},
        .curtain_closed = [](void*, Shell*) {},
        .toplevel_attention = [](void*, Shell*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t) {},
        .toplevel_hangs = [](void*, Shell*, zwlr_foreign_toplevel_handle_v1*) {},
        .toplevel_icon = [](void*, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1*, std::uint32_t, std::uint32_t, std::uint32_t, std::int32_t file) { ::close(file); },
        .window_place = [](void*, Shell*, wl_surface*, std::int32_t, std::int32_t) {},
        .window_area = [](void*, Shell*, std::int32_t, std::int32_t, std::int32_t, std::int32_t) {},
        .window_areas_done = [](void*, Shell*) {},
    };
}

}
