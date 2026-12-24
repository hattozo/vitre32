// SPDX-License-Identifier: BSD-2-Clause
#include "Stream.h"

#include <LibVitre32Core/Log.h>

#include <QSocketNotifier>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>
#include <wayland-client.h>

#include <pipewire/pipewire.h>
#include <spa/param/buffers.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

namespace Vitre32 {

static constexpr int s_maximumRate = 60; // images per second
static constexpr int s_buffers = 4;
static constexpr int s_repeatInterval = 1000; // milliseconds

namespace {

// wl_shm names formats by their value in memory as a little-endian number, and
// PipeWire by the order of the bytes.
struct Format {
    std::uint32_t shm;
    spa_video_format spa;
};
constexpr Format s_formats[] = {
    { WL_SHM_FORMAT_XRGB8888, SPA_VIDEO_FORMAT_BGRx },
    { WL_SHM_FORMAT_ARGB8888, SPA_VIDEO_FORMAT_BGRA },
    { WL_SHM_FORMAT_XBGR8888, SPA_VIDEO_FORMAT_RGBx },
    { WL_SHM_FORMAT_ABGR8888, SPA_VIDEO_FORMAT_RGBA },
    { WL_SHM_FORMAT_RGBX8888, SPA_VIDEO_FORMAT_xBGR },
    { WL_SHM_FORMAT_RGBA8888, SPA_VIDEO_FORMAT_ABGR },
    { WL_SHM_FORMAT_BGRX8888, SPA_VIDEO_FORMAT_xRGB },
    { WL_SHM_FORMAT_BGRA8888, SPA_VIDEO_FORMAT_ARGB },
};

}

PipeWire::PipeWire()
{
    pw_init(nullptr, nullptr);
    m_loop = pw_loop_new(nullptr);
    m_context = pw_context_new(m_loop, nullptr, 0);
    auto* notifier = new QSocketNotifier(pw_loop_get_fd(m_loop), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this] {
        pw_loop_enter(m_loop);
        pw_loop_iterate(m_loop, 0);
        pw_loop_leave(m_loop);
    });
}

PipeWire::~PipeWire()
{
    if (m_core)
        pw_core_disconnect(m_core);
    pw_context_destroy(m_context);
    pw_loop_destroy(m_loop);
}

pw_core* PipeWire::Core()
{
    if (m_core)
        return m_core;
    m_core = pw_context_connect(m_context, nullptr, 0);
    if (!m_core) {
        Log(LogLevel::Error, "Portal", "cannot share the screen, PipeWire is not running");
        return nullptr;
    }
    static spa_hook s_hook;
    static pw_core_events const events = {
        .version = PW_VERSION_CORE_EVENTS,
        .error = [](void* data, std::uint32_t id, int, int result, char const* message) {
            Log(LogLevel::Warning, "Portal", std::string("PipeWire: ") + message);
            // PipeWire ended. Forget the connection, but not while in it.
            if (id == PW_ID_CORE && result == -EPIPE) {
                auto* self = static_cast<PipeWire*>(data);
                QMetaObject::invokeMethod(self, [self] {
                    if (self->m_core)
                        pw_core_disconnect(self->m_core);
                    self->m_core = nullptr; }, Qt::QueuedConnection);
            } },
    };
    s_hook = {};
    pw_core_add_listener(m_core, &s_hook, &events, this);
    return m_core;
}

Stream::Stream(PipeWire& pipeWire, CaptureDisplay& display, bool isWindow, QString const& id, bool withCursor)
    : m_pipeWire(pipeWire)
    , m_display(display)
    , m_capture(display, isWindow, id, withCursor)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Stream::Next);
    m_repeatTimer.setSingleShot(true);
    connect(&m_repeatTimer, &QTimer::timeout, this, &Stream::Repeat);
    connect(&m_capture, &Capture::Stopped, this, &Stream::Stopped, Qt::QueuedConnection);
    connect(&m_capture, &Capture::ConstraintsChanged, this, &Stream::Constrained);
    if (!m_capture.IsValid())
        QMetaObject::invokeMethod(this, &Stream::Stopped, Qt::QueuedConnection);
}

Stream::~Stream()
{
    m_capture.Cancel();
    // This removes the buffers.
    if (m_stream)
        pw_stream_destroy(m_stream);
}

void Stream::Constrained()
{
    if (!m_stream) {
        Connect();
        return;
    }
    if (m_capture.Size() == m_size)
        return;
    // A window changed its size, or a screen its mode.
    alignas(8) std::uint8_t space[2048];
    auto params = FormatParams(space, sizeof(space));
    pw_stream_update_params(m_stream, params.data(), std::uint32_t(params.size()));
}

bool Stream::MustConvert() const
{
    auto const& offered = m_capture.ShmFormats();
    return std::none_of(std::begin(s_formats), std::end(s_formats), [&](auto const& format) { return std::find(offered.begin(), offered.end(), format.shm) != offered.end(); });
}

std::vector<spa_pod const*> Stream::FormatParams(void* space, std::size_t size) const
{
    auto builder = SPA_POD_BUILDER_INIT(space, std::uint32_t(size));
    std::vector<spa_pod const*> params;
    spa_rectangle const rectangle { std::uint32_t(m_capture.Size().width()), std::uint32_t(m_capture.Size().height()) };
    spa_fraction const variable { 0, 1 };
    spa_fraction const maximum { s_maximumRate, 1 };
    spa_fraction const minimum { 1, 1 };
    bool const convert = MustConvert();
    auto const& offered = m_capture.ShmFormats();
    if (convert && !SharedImage::Choose(offered, false))
        return params;
    for (auto const& format : s_formats) {
        // The first one is what every program understands.
        if (convert ? &format != s_formats : std::find(offered.begin(), offered.end(), format.shm) == offered.end())
            continue;
        params.push_back(static_cast<spa_pod const*>(spa_pod_builder_add_object(&builder,
            SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
            SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
            SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
            SPA_FORMAT_VIDEO_format, SPA_POD_Id(format.spa),
            SPA_FORMAT_VIDEO_size, SPA_POD_Rectangle(&rectangle),
            SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&variable),
            SPA_FORMAT_VIDEO_maxFramerate, SPA_POD_CHOICE_RANGE_Fraction(&maximum, &minimum, &maximum))));
    }
    return params;
}

void Stream::Connect()
{
    auto* core = m_pipeWire.Core();
    alignas(8) std::uint8_t space[2048];
    auto params = FormatParams(space, sizeof(space));
    if (!core || params.empty()) {
        if (params.empty())
            Log(LogLevel::Error, "Portal", "the compositor offers no usable image format");
        QMetaObject::invokeMethod(this, &Stream::Stopped, Qt::QueuedConnection);
        return;
    }
    m_stream = pw_stream_new(core, "Vitre32 screen",
        pw_properties_new(PW_KEY_MEDIA_CLASS, "Video/Source", PW_KEY_MEDIA_ROLE, "Screen", nullptr));

    static pw_stream_events const events = {
        .version = PW_VERSION_STREAM_EVENTS,
        .state_changed = [](void* data, pw_stream_state, pw_stream_state state, char const* error) {
            auto* self = static_cast<Stream*>(data);
            if (state == PW_STREAM_STATE_ERROR) {
                Log(LogLevel::Error, "Portal", std::string("the video stream failed: ") + (error ? error : "unknown error"));
                QMetaObject::invokeMethod(self, &Stream::Stopped, Qt::QueuedConnection);
            }
            if (state == PW_STREAM_STATE_PAUSED && !self->m_node) {
                self->m_node = pw_stream_get_node_id(self->m_stream);
                QMetaObject::invokeMethod(self, &Stream::Ready, Qt::QueuedConnection);
            }
            self->SetStreaming(state == PW_STREAM_STATE_STREAMING); },
        .param_changed = [](void* data, std::uint32_t id, spa_pod const* param) {
            if (id == SPA_PARAM_Format && param)
                static_cast<Stream*>(data)->FormatChosen(param); },
        .add_buffer = [](void* data, pw_buffer* buffer) { static_cast<Stream*>(data)->AddBuffer(buffer); },
        .remove_buffer = [](void* data, pw_buffer* buffer) { static_cast<Stream*>(data)->RemoveBuffer(buffer); },
    };
    static_assert(PW_VERSION_STREAM_EVENTS >= 2);
    m_hook = std::make_unique<spa_hook>();
    pw_stream_add_listener(m_stream, m_hook.get(), &events, this);
    int const result = pw_stream_connect(m_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
        pw_stream_flags(PW_STREAM_FLAG_DRIVER | PW_STREAM_FLAG_ALLOC_BUFFERS), params.data(), std::uint32_t(params.size()));
    if (result < 0)
        QMetaObject::invokeMethod(this, &Stream::Stopped, Qt::QueuedConnection);
}

void Stream::FormatChosen(spa_pod const* param)
{
    spa_video_info_raw info {};
    if (spa_format_video_raw_parse(param, &info) < 0)
        return;
    m_size = { int(info.size.width), int(info.size.height) };
    m_stride = m_size.width() * 4;
    for (auto const& format : s_formats) {
        if (format.spa == info.format)
            m_shmFormat = format.shm;
    }
    m_capture.StartOver(); // it may still be writing into the old one
    m_converted = MustConvert() ? std::make_unique<SharedImage>(m_display.Shm(), m_size, SharedImage::Choose(m_capture.ShmFormats(), false)) : nullptr;

    alignas(8) std::uint8_t space[1024];
    auto builder = SPA_POD_BUILDER_INIT(space, sizeof(space));
    spa_pod const* params[] = {
        static_cast<spa_pod const*>(spa_pod_builder_add_object(&builder,
            SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
            SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(s_buffers, 2, 8),
            SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
            SPA_PARAM_BUFFERS_size, SPA_POD_Int(m_stride * m_size.height()),
            SPA_PARAM_BUFFERS_stride, SPA_POD_Int(m_stride),
            SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(1 << SPA_DATA_MemFd))),
        static_cast<spa_pod const*>(spa_pod_builder_add_object(&builder,
            SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
            SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
            SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_header)))),
    };
    pw_stream_update_params(m_stream, params, 2);
}

void Stream::AddBuffer(pw_buffer* buffer)
{
    // The compositor writes right into the memory that the other program reads.
    std::size_t const size = std::size_t(m_stride) * std::size_t(m_size.height());
    int const file = ::memfd_create("vitre32-portal", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (file < 0 || ::ftruncate(file, off_t(size)) != 0) {
        Log(LogLevel::Error, "Portal", "no memory for the images");
        if (file >= 0)
            ::close(file);
        return;
    }
    // Neither side can crash the other by making it smaller.
    ::fcntl(file, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL);
    auto* memory = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    wl_buffer* wayland = nullptr;
    if (!m_converted) {
        auto* pool = wl_shm_create_pool(m_display.Shm(), file, std::int32_t(size));
        wayland = wl_shm_pool_create_buffer(pool, 0, m_size.width(), m_size.height(), m_stride, m_shmFormat);
        wl_shm_pool_destroy(pool);
    }
    buffer->user_data = new Buffer { memory == MAP_FAILED ? nullptr : memory, size, wayland };

    auto& data = buffer->buffer->datas[0];
    data.type = SPA_DATA_MemFd;
    data.flags = SPA_DATA_FLAG_READWRITE;
    data.fd = file;
    data.mapoffset = 0;
    data.maxsize = std::uint32_t(size);
    data.data = memory == MAP_FAILED ? nullptr : memory;
}

void Stream::RemoveBuffer(pw_buffer* buffer)
{
    if (buffer == m_current || buffer == m_last) {
        // There will be new ones, which need an image right away.
        m_capture.StartOver();
        if (m_streaming)
            m_timer.start(0);
    }
    if (m_current == buffer)
        m_current = nullptr;
    if (m_last == buffer)
        m_last = nullptr;
    auto* own = static_cast<Buffer*>(buffer->user_data);
    if (!own)
        return;
    if (own->wayland)
        wl_buffer_destroy(own->wayland);
    if (own->data)
        ::munmap(own->data, own->size);
    ::close(int(buffer->buffer->datas[0].fd));
    buffer->user_data = nullptr;
    delete own;
}

void Stream::SetStreaming(bool streaming)
{
    if (streaming == m_streaming)
        return;
    m_streaming = streaming;
    if (streaming) {
        m_repeats = 0;
        m_timer.start(0);
        return;
    }
    // The buffer stays with us until it goes on.
    m_timer.stop();
    m_repeatTimer.stop();
    m_capture.StartOver();
}

void Stream::Next()
{
    if (!m_streaming)
        return;
    if (!m_current)
        m_current = pw_stream_dequeue_buffer(m_stream);
    // The other program still has all of them, or the size is about to change.
    if (!m_current || !m_current->user_data || m_size != m_capture.Size()) {
        m_timer.start(1000 / s_maximumRate);
        return;
    }
    auto* target = m_converted ? m_converted->Buffer() : static_cast<Buffer*>(m_current->user_data)->wayland;
    if (!target) {
        Log(LogLevel::Error, "Portal", "no memory for the images");
        Q_EMIT Stopped();
        return;
    }
    m_capture.Copy(target, [this](Capture::Result result) { Copied(result); });
}

void Stream::Copied(Capture::Result result)
{
    if (result != Capture::Result::Ready) {
        m_timer.start(result == Capture::Result::WrongBuffer ? 1000 / s_maximumRate : 200);
        return;
    }
    if (auto* own = static_cast<Buffer*>(m_current->user_data); m_converted && own->data) {
        auto const image = m_converted->View().convertToFormat(QImage::Format_RGB32);
        std::memcpy(own->data, image.constBits(), std::min(own->size, std::size_t(image.sizeInBytes())));
    }
    Send(std::exchange(m_current, nullptr));

    // The next image comes when something changes, but not too soon.
    qint64 const interval = 1000 / s_maximumRate;
    qint64 const elapsed = m_lastFrame.isValid() ? m_lastFrame.restart() : (m_lastFrame.start(), interval);
    m_timer.start(int(qBound(qint64(0), interval - elapsed, interval)));
}

// While nothing moves, the compositor sends nothing. But the first image may
// come before the receiver is ready, and others may join later.
void Stream::Repeat()
{
    ++m_repeats;
    auto* buffer = m_streaming && m_last ? pw_stream_dequeue_buffer(m_stream) : nullptr;
    if (!buffer) {
        // All of them may be waiting because a cycle came too early to run.
        if (m_streaming && pw_stream_is_driving(m_stream))
            pw_stream_trigger_process(m_stream);
        m_repeatTimer.start(m_repeats < 10 ? 100 : s_repeatInterval);
        return;
    }
    auto const* from = static_cast<Buffer*>(m_last->user_data);
    auto const* to = static_cast<Buffer*>(buffer->user_data);
    if (from && to && from != to && from->data && to->data && from->size == to->size)
        std::memcpy(to->data, from->data, to->size);
    Send(buffer);
}

void Stream::Send(pw_buffer* buffer)
{
    m_last = buffer;
    m_repeatTimer.start(m_repeats < 10 ? 100 : s_repeatInterval);
    auto* chunk = buffer->buffer->datas[0].chunk;
    chunk->offset = 0;
    chunk->size = std::uint32_t(m_stride * m_size.height());
    chunk->stride = m_stride;
    chunk->flags = SPA_CHUNK_FLAG_NONE;
    if (auto* header = static_cast<spa_meta_header*>(spa_buffer_find_meta_data(buffer->buffer, SPA_META_Header, sizeof(spa_meta_header)))) {
        timespec now {};
        ::clock_gettime(CLOCK_MONOTONIC, &now);
        header->pts = std::int64_t(now.tv_sec) * 1000000000 + now.tv_nsec;
        header->flags = 0;
        header->seq = m_sequence++;
        header->dts_offset = 0;
    }
    pw_stream_queue_buffer(m_stream, buffer);
    if (pw_stream_is_driving(m_stream))
        pw_stream_trigger_process(m_stream);
}

}
