// SPDX-License-Identifier: BSD-2-Clause
#include "SharedImage.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace Vitre32 {

namespace {

// wl_shm names formats after the order in a little-endian number, as Qt does
// only for those that are one number per pixel.
struct Format {
    std::uint32_t shm;
    QImage::Format qt;
    int bytes; // per pixel
    bool hasAlpha;
};
constexpr Format s_formats[] = {
    { WL_SHM_FORMAT_ARGB8888, QImage::Format_ARGB32_Premultiplied, 4, true },
    { WL_SHM_FORMAT_ABGR8888, QImage::Format_RGBA8888_Premultiplied, 4, true },
    { WL_SHM_FORMAT_XRGB8888, QImage::Format_RGB32, 4, false },
    { WL_SHM_FORMAT_XBGR8888, QImage::Format_RGBX8888, 4, false },
    { WL_SHM_FORMAT_BGR888, QImage::Format_RGB888, 3, false },
    { WL_SHM_FORMAT_RGB888, QImage::Format_BGR888, 3, false },
    { WL_SHM_FORMAT_XRGB2101010, QImage::Format_RGB30, 4, false },
    { WL_SHM_FORMAT_XBGR2101010, QImage::Format_BGR30, 4, false },
    { WL_SHM_FORMAT_RGB565, QImage::Format_RGB16, 2, false },
};

}

std::uint32_t SharedImage::Choose(std::vector<std::uint32_t> const& formats, bool withAlpha)
{
    std::uint32_t second = 0;
    for (auto const& format : s_formats) {
        if (std::find(formats.begin(), formats.end(), format.shm) == formats.end())
            continue;
        if (format.hasAlpha == withAlpha)
            return format.shm;
        if (!second)
            second = format.shm;
    }
    return second;
}

SharedImage::SharedImage(wl_shm* shm, QSize size, std::uint32_t format)
    : m_size(size)
{
    auto const* known = std::find_if(std::begin(s_formats), std::end(s_formats), [&](auto const& f) { return f.shm == format; });
    if (known == std::end(s_formats) || size.isEmpty())
        return;
    m_format = known->qt;
    m_stride = (size.width() * known->bytes + 3) & ~3;
    m_bytes = std::size_t(m_stride) * std::size_t(size.height());

    auto const* directory = std::getenv("XDG_RUNTIME_DIR");
    auto path = std::string(directory ? directory : "/tmp") + "/vitre32-image-XXXXXX";
    int const file = ::mkstemp(path.data());
    if (file < 0)
        return;
    ::unlink(path.c_str());
    if (::ftruncate(file, off_t(m_bytes)) == 0) {
        if (auto* memory = ::mmap(nullptr, m_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0); memory != MAP_FAILED) {
            m_memory = memory;
            auto* pool = wl_shm_create_pool(shm, file, std::int32_t(m_bytes));
            m_buffer = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), m_stride, format);
            wl_shm_pool_destroy(pool);
        }
    }
    ::close(file);
}

SharedImage::~SharedImage()
{
    if (m_buffer)
        wl_buffer_destroy(m_buffer);
    if (m_memory)
        ::munmap(m_memory, m_bytes);
}

QImage SharedImage::View() const
{
    if (!m_memory)
        return {};
    return QImage(static_cast<uchar const*>(m_memory), m_size.width(), m_size.height(), m_stride, m_format);
}

}
