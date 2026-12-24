// SPDX-License-Identifier: BSD-2-Clause
#include "ClipboardOwner.h"

#include "ext-data-control-v1-client-protocol.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <poll.h>
#include <string>
#include <unistd.h>

namespace Vitre32 {

namespace {

struct Owner {
    std::string data;
    wl_seat* seat { nullptr };
    ext_data_control_manager_v1* manager { nullptr };
    bool done { false };
};

void Send(Owner const& owner, int fd)
{
    // A program that asks and then doesn't read must not hold this up forever.
    for (std::size_t sent = 0; sent < owner.data.size();) {
        pollfd wait { fd, POLLOUT, 0 };
        if (::poll(&wait, 1, 5000) <= 0)
            break;
        auto const size = ::write(fd, owner.data.data() + sent, std::min<std::size_t>(owner.data.size() - sent, 4096));
        if (size < 0 && errno != EINTR)
            break;
        if (size > 0)
            sent += std::size_t(size);
    }
    ::close(fd);
}

}

int OwnClipboard(char const* path)
{
    Owner owner;
    {
        std::ifstream file(path, std::ios::binary);
        owner.data.assign(std::istreambuf_iterator<char>(file), {});
    }
    ::unlink(path);
    ::signal(SIGPIPE, SIG_IGN);
    auto* display = wl_display_connect(nullptr);
    if (!display || owner.data.empty())
        return 1;

    static wl_registry_listener const registryListener = {
        .global = [](void* data, wl_registry* registry, std::uint32_t name, char const* interface, std::uint32_t) {
            auto* o = static_cast<Owner*>(data);
            if (std::strcmp(interface, wl_seat_interface.name) == 0 && !o->seat)
                o->seat = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
            else if (std::strcmp(interface, ext_data_control_manager_v1_interface.name) == 0)
                o->manager = static_cast<ext_data_control_manager_v1*>(wl_registry_bind(registry, name, &ext_data_control_manager_v1_interface, 1));
        },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {},
    };
    wl_registry_add_listener(wl_display_get_registry(display), &registryListener, &owner);
    wl_display_roundtrip(display);
    if (!owner.seat || !owner.manager) {
        std::cerr << "Shot: this compositor has no clipboard for background programs\n";
        return 1;
    }

    auto* device = ext_data_control_manager_v1_get_data_device(owner.manager, owner.seat);
    static ext_data_control_device_v1_listener const deviceListener = {
        .data_offer = [](void*, ext_data_control_device_v1*, ext_data_control_offer_v1* offer) {
            static ext_data_control_offer_v1_listener const offerListener = { .offer = [](void*, ext_data_control_offer_v1*, char const*) {} };
            ext_data_control_offer_v1_add_listener(offer, &offerListener, nullptr);
            ext_data_control_offer_v1_destroy(offer); // what others copied does not matter
        },
        .selection = [](void*, ext_data_control_device_v1*, ext_data_control_offer_v1*) {},
        .finished = [](void* data, ext_data_control_device_v1*) { static_cast<Owner*>(data)->done = true; },
        .primary_selection = [](void*, ext_data_control_device_v1*, ext_data_control_offer_v1*) {},
    };
    ext_data_control_device_v1_add_listener(device, &deviceListener, &owner);
    auto* source = ext_data_control_manager_v1_create_data_source(owner.manager);
    static ext_data_control_source_v1_listener const sourceListener = {
        .send = [](void* data, ext_data_control_source_v1*, char const*, std::int32_t fd) { Send(*static_cast<Owner*>(data), fd); },
        .cancelled = [](void* data, ext_data_control_source_v1*) { static_cast<Owner*>(data)->done = true; },
    };
    ext_data_control_source_v1_add_listener(source, &sourceListener, &owner);
    ext_data_control_source_v1_offer(source, "image/png");
    ext_data_control_device_v1_set_selection(device, source);
    while (!owner.done && wl_display_dispatch(display) >= 0) { }
    wl_display_disconnect(display);
    return 0;
}

}
