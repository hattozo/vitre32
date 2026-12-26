// SPDX-License-Identifier: BSD-2-Clause
#include "PixelBuffer.h"

namespace Vitre {

namespace {

struct Buffer {
    wlr_buffer base; // must be first
    std::uint32_t* pixels;
};

Buffer* FromBase(wlr_buffer* base) { return reinterpret_cast<Buffer*>(base); }

void Destroy(wlr_buffer* base)
{
    auto* buffer = FromBase(base);
    wlr_buffer_finish(base);
    delete[] buffer->pixels;
    delete buffer;
}

bool BeginAccess(wlr_buffer* base, std::uint32_t flags, void** data, std::uint32_t* format, std::size_t* stride)
{
    if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
        return false;
    *data = FromBase(base)->pixels;
    *format = DRM_FORMAT_ARGB8888;
    *stride = std::size_t(base->width) * 4;
    return true;
}

void EndAccess(wlr_buffer*) { }

wlr_buffer_impl const s_impl = {
    .destroy = Destroy,
    .get_dmabuf = nullptr,
    .get_shm = nullptr,
    .begin_data_ptr_access = BeginAccess,
    .end_data_ptr_access = EndAccess,
};

}

static std::uint64_t s_changes = 0;

std::uint64_t PixelChanges() { return s_changes; }

wlr_buffer* CreatePixels(int width, int height, std::function<void(std::uint32_t*)> const& draw)
{
    // A single one only makes the scene draw a place again.
    if (width > 1 || height > 1)
        ++s_changes;
    auto* buffer = new Buffer {};
    buffer->pixels = new std::uint32_t[std::size_t(width) * std::size_t(height)] {};
    wlr_buffer_init(&buffer->base, &s_impl, width, height);
    draw(buffer->pixels);
    return &buffer->base;
}

void SetPixels(wlr_scene_buffer* node, int width, int height, std::function<void(std::uint32_t*)> const& draw)
{
    if (width <= 0 || height <= 0) {
        wlr_scene_buffer_set_buffer(node, nullptr);
        return;
    }
    auto* buffer = CreatePixels(width, height, draw);
    wlr_scene_buffer_set_buffer(node, buffer);
    // Pixel art must stay sharp on scaled outputs.
    wlr_scene_buffer_set_filter_mode(node, WLR_SCALE_FILTER_NEAREST);
    // The scene keeps its own reference.
    wlr_buffer_drop(buffer);
}

}
