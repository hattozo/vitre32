// SPDX-License-Identifier: BSD-2-Clause
#include "XConfinement.h"

#include <xcb/record.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#include <cstdlib>
#include <cstring>
#include <utility>

namespace Vitre {

XConfinement::XConfinement(wl_event_loop* loop, char const* display, std::function<void()> changed)
    : m_changed(std::move(changed))
{
    // One of its own: the answers would otherwise be read together with the events of the
    // window manager, which then nobody looks at.
    m_connection = xcb_connect(display, nullptr);
    if (xcb_connection_has_error(m_connection)) {
        xcb_disconnect(std::exchange(m_connection, nullptr));
        return;
    }
    m_root = xcb_setup_roots_iterator(xcb_get_setup(m_connection)).data->root;
    auto const* extension = xcb_get_extension_data(m_connection, &xcb_record_id);
    m_recorder = extension && extension->present ? xcb_connect(display, nullptr) : nullptr;
    if (!m_recorder || xcb_connection_has_error(m_recorder)) {
        Close(m_recorder, m_recorderSource);
        Close(m_connection, m_source);
        return;
    }
    std::free(xcb_record_query_version_reply(m_connection, xcb_record_query_version(m_connection, 1, 13), nullptr));
    auto const context = xcb_generate_id(m_connection);
    xcb_record_client_spec_t const all = XCB_RECORD_CS_ALL_CLIENTS;
    xcb_record_range_t range {};
    range.core_requests = { XCB_GRAB_POINTER, XCB_UNGRAB_POINTER };
    std::free(xcb_request_check(m_connection, xcb_record_create_context_checked(m_connection, context, 0, 1, 1, &all, &range)));
    m_source = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_connection), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XConfinement*>(data)->Read();
        return 0; }, this);
    // For as long as there is X. It could only be turned off from the other connection, and
    // when that came first, X never read again what this one sends.
    m_recording = xcb_record_enable_context(m_recorder, context).sequence;
    xcb_flush(m_recorder);
    m_recorderSource = wl_event_loop_add_fd(loop, xcb_get_file_descriptor(m_recorder), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
        static_cast<XConfinement*>(data)->ReadRequests();
        return 0; }, this);
}

XConfinement::~XConfinement()
{
    Close(m_recorder, m_recorderSource);
    Close(m_connection, m_source);
}

void XConfinement::Close(xcb_connection_t*& connection, wl_event_source*& source)
{
    if (source)
        wl_event_source_remove(std::exchange(source, nullptr));
    if (connection)
        xcb_disconnect(std::exchange(connection, nullptr));
}

void XConfinement::ReadRequests()
{
    while (auto* event = xcb_poll_for_event(m_recorder))
        std::free(event);
    void* data = nullptr;
    xcb_generic_error_t* error = nullptr;
    while (m_recording && xcb_poll_for_reply(m_recorder, m_recording, &data, &error)) {
        auto* reply = static_cast<xcb_record_enable_context_reply_t*>(std::exchange(data, nullptr));
        std::free(std::exchange(error, nullptr));
        if (!reply) { // an error, after which there is nothing more
            m_recording = 0;
            break;
        }
        auto const* bytes = xcb_record_enable_context_data(reply);
        int const size = xcb_record_enable_context_data_length(reply);
        // One request at a time. 0 is one that a program has sent.
        if (reply->category == 1 && !reply->client_swapped && size >= 4) {
            xcb_grab_pointer_request_t request {};
            if (bytes[0] == XCB_GRAB_POINTER && size >= int(sizeof request)) {
                std::memcpy(&request, bytes, sizeof request);
                request.confine_to ? Ask(request.confine_to) : Free();
            } else if (bytes[0] == XCB_UNGRAB_POINTER) {
                Free();
            }
        }
        std::free(reply);
    }
    if (xcb_connection_has_error(m_recorder)) {
        m_recording = 0;
        Close(m_recorder, m_recorderSource);
        Free();
    }
}

void XConfinement::Ask(std::uint32_t window)
{
    if (!m_connection)
        return;
    if (m_size)
        xcb_discard_reply(m_connection, m_size), xcb_discard_reply(m_connection, m_place);
    m_window = window;
    // Whoever holds the pointer may end without a word, and its window with it.
    std::uint32_t const events = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_change_window_attributes(m_connection, window, XCB_CW_EVENT_MASK, &events);
    m_size = xcb_get_geometry(m_connection, window).sequence;
    m_place = xcb_translate_coordinates(m_connection, window, m_root, 0, 0).sequence;
    xcb_flush(m_connection);
    // xcb also reads while it sends, and then the event loop would not tell of an answer.
    Read();
}

void XConfinement::Hurry()
{
    auto const now = std::chrono::steady_clock::now();
    if (!m_connection || !m_area || now - m_lastHurry < std::chrono::milliseconds(8))
        return;
    m_lastHurry = now;
    xcb_discard_reply(m_connection, xcb_get_input_focus(m_connection).sequence);
    xcb_flush(m_connection);
    Read();
}

void XConfinement::Free()
{
    if (m_connection && m_size)
        xcb_discard_reply(m_connection, m_size), xcb_discard_reply(m_connection, m_place);
    m_size = m_place = 0;
    m_window = 0;
    if (std::exchange(m_area, std::nullopt))
        m_changed();
}

void XConfinement::Read()
{
    bool isGone = false;
    bool hasMoved = false;
    while (auto* event = xcb_poll_for_event(m_connection)) {
        auto const type = event->response_type & 0x7f;
        // All three have the window at the same place.
        auto const window = reinterpret_cast<xcb_unmap_notify_event_t const*>(event)->window;
        if (m_window && window == m_window) {
            isGone = isGone || type == XCB_UNMAP_NOTIFY || type == XCB_DESTROY_NOTIFY;
            hasMoved = hasMoved || type == XCB_CONFIGURE_NOTIFY;
            if (type == XCB_MAP_NOTIFY)
                isGone = false;
        }
        std::free(event);
    }
    if (xcb_connection_has_error(m_connection)) {
        m_size = m_place = 0;
        Close(m_connection, m_source);
        Free();
        return;
    }
    void* data = nullptr;
    xcb_generic_error_t* error = nullptr;
    // The answer to the second question comes last.
    if (m_place && xcb_poll_for_reply(m_connection, m_place, &data, &error)) {
        auto* place = static_cast<xcb_translate_coordinates_reply_t*>(std::exchange(data, nullptr));
        std::free(std::exchange(error, nullptr));
        xcb_poll_for_reply(m_connection, m_size, &data, &error);
        auto* size = static_cast<xcb_get_geometry_reply_t*>(data);
        std::free(error);
        m_size = m_place = 0;
        if (place && size) {
            m_area = wlr_box { place->dst_x, place->dst_y, size->width, size->height };
            m_changed();
        }
        std::free(place);
        std::free(size);
    }
    if (isGone)
        Free();
    else if (hasMoved && !m_size)
        Ask(m_window);
}

}
