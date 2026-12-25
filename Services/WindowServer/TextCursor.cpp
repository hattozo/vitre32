// SPDX-License-Identifier: BSD-2-Clause
#include "TextCursor.h"

#include "Output.h"
#include "PixelBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace Vitre {

static constexpr int s_interval = 8; // milliseconds
static constexpr std::uint32_t s_black = 0xff000000;
static constexpr int s_nearGray = 40; // closer to it, the inverted color is hard to see

static int Brightness(std::uint32_t pixel)
{
    return int((pixel >> 16 & 0xff) * 299 + (pixel >> 8 & 0xff) * 587 + (pixel & 0xff) * 114) / 1000;
}

TextCursor::TextCursor(Server& server, wlr_cursor* cursor)
    : m_server(server)
    , m_cursor(cursor)
    , m_timer(wl_event_loop_add_timer(wl_display_get_event_loop(server.Display()), [](void* data) {
        auto* self = static_cast<TextCursor*>(data);
        self->m_waiting = false;
        if (std::exchange(self->m_again, false))
            self->Update();
        return 0; }, this))
{
}

TextCursor::~TextCursor() { wl_event_source_remove(m_timer); }

bool TextCursor::Show(wlr_xcursor_manager* theme, char const* name)
{
    Hide();
    if (std::strcmp(name, "text") != 0 && std::strcmp(name, "vertical-text") != 0)
        return false;
    m_theme = theme;
    m_name = name;
    m_scale = 0;
    m_shown.clear();
    // This decides about the scale, and whether it can be inverted at all.
    Draw();
    return m_image;
}

void TextCursor::Update()
{
    if (!m_image)
        return;
    if (m_waiting) {
        m_again = true;
        return;
    }
    Draw();
    m_waiting = true;
    wl_event_source_timer_update(m_timer, s_interval);
}

void TextCursor::Draw()
{
    auto* output = wlr_output_layout_output_at(m_server.OutputLayout(), m_cursor->x, m_cursor->y);
    float const scale = output ? output->scale : 1;
    if (scale != m_scale) {
        m_image = nullptr;
        m_scale = scale;
        m_shown.clear();
        if (!wlr_xcursor_manager_load(m_theme, scale))
            return;
        auto const* cursor = wlr_xcursor_manager_get_xcursor(m_theme, m_name.c_str(), scale);
        if (!cursor || cursor->image_count != 1)
            return;
        auto const* image = cursor->images[0];
        auto const* pixels = reinterpret_cast<std::uint32_t const*>(image->buffer);
        if (!std::all_of(pixels, pixels + std::size_t(image->width) * image->height, [](auto pixel) { return !(pixel & ~s_black); }))
            return;
        m_image = image;
    }
    if (!m_image)
        return;

    std::size_t const size = std::size_t(m_image->width) * m_image->height;
    std::vector<std::uint32_t> pixels(size);
    std::memcpy(pixels.data(), m_image->buffer, size * 4);
    if (auto const below = output ? Below(output, scale) : std::vector<std::uint32_t> {}; !below.empty()) {
        // Without help from the graphics card, the pointer is itself part of
        // what was read. Then only what is beside it counts.
        bool const isInImage = !output->hardware_cursor || output->software_cursor_locks > 0;
        long sum = 0;
        long count = 0;
        for (std::size_t i = 0; i < size; ++i) {
            if (!pixels[i] && below[i]) {
                sum += Brightness(below[i]);
                ++count;
            }
        }
        bool const isDark = count && sum / count < 128;
        for (std::size_t i = 0; i < size; ++i) {
            if (pixels[i] != s_black)
                continue; // nothing, or the shadow
            if (isInImage || !below[i] || std::abs(Brightness(below[i]) - 128) < s_nearGray)
                pixels[i] = isDark ? 0xffffffff : s_black;
            else
                pixels[i] = ~below[i] | s_black;
        }
    }
    if (pixels == m_shown)
        return;
    m_shown = std::move(pixels);
    auto* buffer = CreatePixels(int(m_image->width), int(m_image->height), [&](std::uint32_t* target) { std::copy(m_shown.begin(), m_shown.end(), target); });
    // It wants the hot spot in the units of the desktop.
    wlr_cursor_set_buffer(m_cursor, buffer, std::int32_t(std::lround(float(m_image->hotspot_x) / scale)),
        std::int32_t(std::lround(float(m_image->hotspot_y) / scale)), scale);
    wlr_buffer_drop(buffer);
}

std::vector<std::uint32_t> TextCursor::Below(wlr_output* output, float scale) const
{
    auto const* own = static_cast<Output*>(output->data);
    auto* buffer = own ? own->LastImage() : nullptr;
    if (!buffer || output->transform != WL_OUTPUT_TRANSFORM_NORMAL)
        return {};
    auto const area = own->Area();
    int const x = int((m_cursor->x - area.x) * double(scale)) - int(m_image->hotspot_x);
    int const y = int((m_cursor->y - area.y) * double(scale)) - int(m_image->hotspot_y);
    int const width = int(m_image->width);
    int const height = int(m_image->height);
    int const left = std::max(x, 0);
    int const top = std::max(y, 0);
    int const right = std::min(x + width, buffer->width);
    int const bottom = std::min(y + height, buffer->height);
    if (left >= right || top >= bottom)
        return {};

    auto* texture = wlr_texture_from_buffer(m_server.Renderer(), buffer);
    if (!texture)
        return {};
    // Drivers can read in one of these orders.
    auto const preferred = wlr_texture_preferred_read_format(texture);
    bool const swapped = preferred == DRM_FORMAT_ABGR8888 || preferred == DRM_FORMAT_XBGR8888;
    std::vector<std::uint32_t> pixels(std::size_t(width) * std::size_t(height));
    wlr_texture_read_pixels_options const options {
        .data = pixels.data(),
        .format = swapped ? preferred : DRM_FORMAT_XRGB8888,
        .stride = std::uint32_t(width) * 4,
        .dst_x = std::uint32_t(left - x),
        .dst_y = std::uint32_t(top - y),
        .src_box = { left, top, right - left, bottom - top },
    };
    bool const read = wlr_texture_read_pixels(texture, &options);
    wlr_texture_destroy(texture);
    if (!read)
        return {};
    for (int row = top - y; row < bottom - y; ++row) {
        for (int column = left - x; column < right - x; ++column) {
            auto& pixel = pixels[std::size_t(row) * std::size_t(width) + std::size_t(column)];
            if (swapped)
                pixel = (pixel & 0xff00) | (pixel & 0xff) << 16 | (pixel >> 16 & 0xff);
            pixel |= s_black;
        }
    }
    return pixels;
}

}
