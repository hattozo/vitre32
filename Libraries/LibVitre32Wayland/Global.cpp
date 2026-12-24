// SPDX-License-Identifier: BSD-2-Clause
#include "Global.h"

#include <QGuiApplication>

#include <algorithm>
#include <cstring>
#include <wayland-client.h>

namespace Vitre32 {

void* BindGlobal(wl_interface const* interface, std::uint32_t maximumVersion, std::function<void(void*)> const& prepare)
{
    auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland)
        return nullptr;
    struct Search {
        wl_interface const* interface;
        std::uint32_t maximumVersion;
        std::function<void(void*)> const& prepare;
        void* found;
    } search { interface, maximumVersion, prepare, nullptr };

    // A queue of its own, to not run other listeners from here.
    auto* display = wayland->display();
    auto* queue = wl_display_create_queue(display);
    auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
    auto* registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    static wl_registry_listener const listener = {
        .global = [](void* data, wl_registry* r, std::uint32_t name, char const* type, std::uint32_t version) {
            auto* s = static_cast<Search*>(data);
            if (s->found || std::strcmp(type, s->interface->name) != 0)
                return;
            s->found = wl_registry_bind(r, name, s->interface, std::min(version, s->maximumVersion));
            if (s->prepare)
                s->prepare(s->found);
        },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {},
    };
    wl_registry_add_listener(registry, &listener, &search);
    wl_display_roundtrip_queue(display, queue);
    if (search.found && prepare)
        wl_display_roundtrip_queue(display, queue);
    wl_registry_destroy(registry);
    // Its objects' events must arrive on Qt's queue.
    if (search.found)
        wl_proxy_set_queue(static_cast<wl_proxy*>(search.found), nullptr);
    wl_event_queue_destroy(queue);
    return search.found;
}

}
