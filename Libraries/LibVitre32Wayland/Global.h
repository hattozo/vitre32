// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <functional>

struct wl_interface;

namespace Vitre32 {

// Binds one of the compositor's globals, on Qt's connection. Null if it has no
// such one, or if this isn't Wayland.
//
// `prepare` can add a listener, which then gets the first events before this
// returns.
void* BindGlobal(wl_interface const*, std::uint32_t maximumVersion, std::function<void(void*)> const& prepare = {});

}
