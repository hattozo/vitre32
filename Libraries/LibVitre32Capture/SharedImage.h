// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>

#include <cstdint>
#include <vector>

struct wl_buffer;
struct wl_shm;

namespace Vitre32 {

// Memory that the compositor writes an image into. Which format it wants
// depends on the graphics driver: some only offer three bytes per pixel.
class SharedImage {
public:
    // The first of the formats that this can read, preferring one with
    // transparency or without. Zero if there is none.
    static std::uint32_t Choose(std::vector<std::uint32_t> const& formats, bool withAlpha);

    SharedImage(wl_shm*, QSize, std::uint32_t format);
    ~SharedImage();
    SharedImage(SharedImage const&) = delete;
    SharedImage& operator=(SharedImage const&) = delete;

    wl_buffer* Buffer() const { return m_buffer; } // null if there was no memory
    QSize Size() const { return m_size; }
    // Without a copy: only valid as long as this is.
    QImage View() const;

private:
    QSize m_size;
    QImage::Format m_format { QImage::Format_Invalid };
    int m_stride { 0 };
    std::size_t m_bytes { 0 };
    void* m_memory { nullptr };
    wl_buffer* m_buffer { nullptr };
};

}
