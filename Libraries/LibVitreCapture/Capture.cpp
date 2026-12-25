// SPDX-License-Identifier: BSD-2-Clause
#include "Capture.h"

#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"
#include "linux-dmabuf-v1-client-protocol.h"

#include <LibVitreCore/Log.h>

#include <QCoreApplication>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>
#include <wayland-client.h>

namespace Vitre {

CaptureDisplay::CaptureDisplay()
    : m_display(wl_display_connect(nullptr))
{
    if (!m_display)
        return;
    m_registry = wl_display_get_registry(m_display);
    static wl_registry_listener const listener = {
        .global = [](void* data, wl_registry* registry, std::uint32_t name, char const* interface, std::uint32_t version) {
            static_cast<CaptureDisplay*>(data)->Bind(registry, name, interface, version);
        },
        .global_remove = [](void* data, wl_registry*, std::uint32_t name) {
            auto* self = static_cast<CaptureDisplay*>(data);
            for (auto const& target : self->m_targets) {
                if (target->output && target->outputName == name) {
                    self->Remove(target.get());
                    return;
                }
            }
        },
    };
    wl_registry_add_listener(m_registry, &listener, this);
    // First the globals, then the screens and windows, then what they are.
    for (int i = 0; i < 3; ++i)
        wl_display_roundtrip(m_display);

    auto* notifier = new QSocketNotifier(wl_display_get_fd(m_display), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &CaptureDisplay::Read);
}

CaptureDisplay::~CaptureDisplay()
{
    if (m_display)
        wl_display_disconnect(m_display);
}

bool CaptureDisplay::IsUsable() const { return m_shm && m_copyManager && m_outputSources; }

void CaptureDisplay::Flush() { wl_display_flush(m_display); }

void CaptureDisplay::Read()
{
    while (wl_display_prepare_read(m_display) != 0)
        wl_display_dispatch_pending(m_display);
    wl_display_flush(m_display);
    if (wl_display_read_events(m_display) < 0 || wl_display_dispatch_pending(m_display) < 0) {
        Log(LogLevel::Error, "Portal", std::string("lost the compositor: ") + std::strerror(wl_display_get_error(m_display)));
        QCoreApplication::exit(1);
        return;
    }
    wl_display_flush(m_display);
}

void CaptureDisplay::Bind(wl_registry* registry, std::uint32_t name, char const* interface, std::uint32_t version)
{
    auto const bind = [&]<typename T>(T*& target, wl_interface const& type, std::uint32_t wanted) {
        if (std::strcmp(interface, type.name) != 0)
            return false;
        target = static_cast<T*>(wl_registry_bind(registry, name, &type, std::min(wanted, version)));
        return true;
    };
    bind(m_shm, wl_shm_interface, 1);
    if (version >= 3)
        bind(m_dmabuf, zwp_linux_dmabuf_v1_interface, 3);
    bind(m_copyManager, ext_image_copy_capture_manager_v1_interface, 1);
    bind(m_outputSources, ext_output_image_capture_source_manager_v1_interface, 1);
    bind(m_windowSources, ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1);
    if (bind(m_windowList, ext_foreign_toplevel_list_v1_interface, 1))
        ListenToWindows();

    // The screen's name came with version 4.
    if (wl_output* output = nullptr; version >= 4 && bind(output, wl_output_interface, 4)) {
        auto target = std::make_unique<CaptureTarget>();
        target->output = output;
        target->outputName = name;
        static wl_output_listener const listener = {
            .geometry = [](void*, wl_output*, int, int, int, int, int, char const*, char const*, int) {},
            .mode = [](void*, wl_output*, std::uint32_t, int, int, int) {},
            .done = [](void* data, wl_output*) { static_cast<CaptureTarget*>(data)->complete = true; },
            .scale = [](void*, wl_output*, int) {},
            .name = [](void* data, wl_output*, char const* id) { static_cast<CaptureTarget*>(data)->id = QString::fromUtf8(id); },
            .description = [](void* data, wl_output*, char const* text) { static_cast<CaptureTarget*>(data)->title = QString::fromUtf8(text); },
        };
        wl_output_add_listener(output, &listener, target.get());
        m_targets.push_back(std::move(target));
    }
}

void CaptureDisplay::ListenToWindows()
{
    static ext_foreign_toplevel_list_v1_listener const listener = {
        .toplevel = [](void* data, ext_foreign_toplevel_list_v1*, ext_foreign_toplevel_handle_v1* handle) {
            auto* self = static_cast<CaptureDisplay*>(data);
            auto target = std::make_unique<CaptureTarget>();
            target->isWindow = true;
            target->window = handle;
            self->m_targets.push_back(std::move(target));
            static auto const find = [](void* display, ext_foreign_toplevel_handle_v1* window) {
                auto const& targets = static_cast<CaptureDisplay*>(display)->m_targets;
                return std::find_if(targets.begin(), targets.end(), [&](auto const& t) { return t->window == window; })->get();
            };
            static ext_foreign_toplevel_handle_v1_listener const windowListener = {
                .closed = [](void* display, ext_foreign_toplevel_handle_v1* window) { static_cast<CaptureDisplay*>(display)->Remove(find(display, window)); },
                .done = [](void* display, ext_foreign_toplevel_handle_v1* window) {
                    find(display, window)->complete = true;
                    Q_EMIT static_cast<CaptureDisplay*>(display)->TargetsChanged(); },
                .title = [](void* display, ext_foreign_toplevel_handle_v1* window, char const* title) { find(display, window)->title = QString::fromUtf8(title); },
                .app_id = [](void* display, ext_foreign_toplevel_handle_v1* window, char const* id) { find(display, window)->appId = QString::fromUtf8(id); },
                .identifier = [](void* display, ext_foreign_toplevel_handle_v1* window, char const* id) { find(display, window)->id = QString::fromUtf8(id); },
            };
            ext_foreign_toplevel_handle_v1_add_listener(handle, &windowListener, self);
        },
        .finished = [](void*, ext_foreign_toplevel_list_v1*) {},
    };
    ext_foreign_toplevel_list_v1_add_listener(m_windowList, &listener, this);
}

void CaptureDisplay::Remove(CaptureTarget const* target)
{
    if (target->window)
        ext_foreign_toplevel_handle_v1_destroy(target->window);
    if (target->output)
        wl_output_release(target->output);
    std::erase_if(m_targets, [&](auto const& other) { return other.get() == target; });
    Q_EMIT TargetsChanged();
}

std::vector<CaptureTarget const*> CaptureDisplay::Targets() const
{
    std::vector<CaptureTarget const*> targets;
    for (auto const& target : m_targets) {
        if (target->complete && (target->isWindow ? m_windowSources != nullptr : m_outputSources != nullptr))
            targets.push_back(target.get());
    }
    return targets;
}

ext_image_capture_source_v1* CaptureDisplay::CreateSource(bool isWindow, QString const& id) const
{
    for (auto const* target : Targets()) {
        if (target->isWindow != isWindow || target->id != id)
            continue;
        return isWindow ? ext_foreign_toplevel_image_capture_source_manager_v1_create_source(m_windowSources, target->window)
                        : ext_output_image_capture_source_manager_v1_create_source(m_outputSources, target->output);
    }
    return nullptr;
}

Capture::Capture(CaptureDisplay& display, bool isWindow, QString const& id, bool withCursor)
    : m_display(display)
    , m_source(display.CreateSource(isWindow, id))
    , m_withCursor(withCursor)
{
    if (m_source)
        CreateSession();
}

void Capture::CreateSession()
{
    m_session = ext_image_copy_capture_manager_v1_create_session(
        m_display.CopyManager(), m_source, m_withCursor ? EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS : 0);
    static ext_image_copy_capture_session_v1_listener const listener = {
        .buffer_size = [](void* data, ext_image_copy_capture_session_v1*, std::uint32_t width, std::uint32_t height) {
            static_cast<Capture*>(data)->m_newSize = { int(width), int(height) };
        },
        .shm_format = [](void* data, ext_image_copy_capture_session_v1*, std::uint32_t format) { static_cast<Capture*>(data)->m_newFormats.push_back(format); },
        .dmabuf_device = [](void* data, ext_image_copy_capture_session_v1*, wl_array* device) {
            if (device->size == sizeof(dev_t))
                std::memcpy(&static_cast<Capture*>(data)->m_device, device->data, sizeof(dev_t)); },
        .dmabuf_format = [](void* data, ext_image_copy_capture_session_v1*, std::uint32_t fourcc, wl_array* modifiers) {
            auto const* first = static_cast<std::uint64_t const*>(modifiers->data);
            static_cast<Capture*>(data)->m_newGraphicsFormats.push_back({ fourcc, { first, first + modifiers->size / sizeof(std::uint64_t) } }); },
        .done = [](void* data, ext_image_copy_capture_session_v1*) {
            auto* self = static_cast<Capture*>(data);
            self->m_size = self->m_newSize;
            self->m_formats = std::exchange(self->m_newFormats, {});
            self->m_graphicsFormats = std::exchange(self->m_newGraphicsFormats, {});
            Q_EMIT self->ConstraintsChanged(); },
        .stopped = [](void* data, ext_image_copy_capture_session_v1*) { Q_EMIT static_cast<Capture*>(data)->Stopped(); },
    };
    ext_image_copy_capture_session_v1_add_listener(m_session, &listener, this);
    m_newFormats.clear();
    m_newGraphicsFormats.clear();
    m_display.Flush();
}

Capture::~Capture()
{
    Cancel();
    if (m_session)
        ext_image_copy_capture_session_v1_destroy(m_session);
    if (m_source)
        ext_image_capture_source_v1_destroy(m_source);
    m_display.Flush();
}

void Capture::Copy(wl_buffer* buffer, std::function<void(Result)> done)
{
    Cancel();
    m_done = std::move(done);
    m_frame = ext_image_copy_capture_session_v1_create_frame(m_session);
    static ext_image_copy_capture_frame_v1_listener const listener = {
        .transform = [](void*, ext_image_copy_capture_frame_v1*, std::uint32_t) {},
        .damage = [](void*, ext_image_copy_capture_frame_v1*, int, int, int, int) {},
        .presentation_time = [](void*, ext_image_copy_capture_frame_v1*, std::uint32_t, std::uint32_t, std::uint32_t) {},
        .ready = [](void* data, ext_image_copy_capture_frame_v1*) { static_cast<Capture*>(data)->Finish(Result::Ready); },
        .failed = [](void* data, ext_image_copy_capture_frame_v1*, std::uint32_t reason) {
            static_cast<Capture*>(data)->Finish(
                reason == EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS ? Result::WrongBuffer : Result::Failed); },
    };
    ext_image_copy_capture_frame_v1_add_listener(m_frame, &listener, this);
    ext_image_copy_capture_frame_v1_attach_buffer(m_frame, buffer);
    // The buffers take turns, so none has the last image.
    ext_image_copy_capture_frame_v1_damage_buffer(m_frame, 0, 0, m_size.width(), m_size.height());
    ext_image_copy_capture_frame_v1_capture(m_frame);
    m_display.Flush();
}

void Capture::Cancel()
{
    if (!m_frame)
        return;
    ext_image_copy_capture_frame_v1_destroy(std::exchange(m_frame, nullptr));
    m_done = nullptr;
    m_display.Flush();
}

void Capture::StartOver()
{
    Cancel();
    if (!m_session)
        return;
    // A session only sends what changed since its last image, and counts one
    // that was cancelled on the way.
    ext_image_copy_capture_session_v1_destroy(m_session);
    CreateSession();
}

void Capture::Finish(Result result)
{
    ext_image_copy_capture_frame_v1_destroy(std::exchange(m_frame, nullptr));
    std::exchange(m_done, nullptr)(result);
}

}
