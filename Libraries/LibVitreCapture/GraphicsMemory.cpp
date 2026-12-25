// SPDX-License-Identifier: BSD-2-Clause
#include "GraphicsMemory.h"

#include "Capture.h"

#ifdef VITRE_HAVE_GBM
#include "linux-dmabuf-v1-client-protocol.h"

#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xf86drm.h>
#endif

namespace Vitre {

#ifdef VITRE_HAVE_GBM

GraphicsImage::~GraphicsImage()
{
    if (m_buffer)
        wl_buffer_destroy(m_buffer);
    for (auto const& plane : m_planes) {
        if (plane.file >= 0)
            ::close(plane.file);
    }
    if (m_object)
        gbm_bo_destroy(m_object);
}

std::unique_ptr<GraphicsMemory> GraphicsMemory::Open(dev_t number)
{
    drmDevice* device = nullptr;
    if (drmGetDeviceFromDevId(number, 0, &device) != 0)
        return nullptr;
    int const file = device->available_nodes & (1 << DRM_NODE_RENDER) ? ::open(device->nodes[DRM_NODE_RENDER], O_RDWR | O_CLOEXEC) : -1;
    drmFreeDevice(&device);
    if (file < 0)
        return nullptr;
    std::unique_ptr<GraphicsMemory> memory(new GraphicsMemory);
    memory->m_number = number;
    memory->m_file = file;
    memory->m_device = gbm_create_device(file);
    return memory->m_device ? std::move(memory) : nullptr;
}

GraphicsMemory::~GraphicsMemory()
{
    if (m_device)
        gbm_device_destroy(m_device);
    if (m_file >= 0)
        ::close(m_file);
}

std::unique_ptr<GraphicsImage> GraphicsMemory::Allocate(CaptureDisplay const& display, QSize size, std::uint32_t fourcc, std::span<std::uint64_t const> modifiers) const
{
    if (!display.Dmabuf() || size.isEmpty() || modifiers.empty())
        return nullptr;
    std::unique_ptr<GraphicsImage> image(new GraphicsImage);
    image->m_object = gbm_bo_create_with_modifiers2(m_device, std::uint32_t(size.width()), std::uint32_t(size.height()), fourcc,
        modifiers.data(), unsigned(modifiers.size()), GBM_BO_USE_RENDERING);
    if (!image->m_object)
        return nullptr;
    image->m_modifier = gbm_bo_get_modifier(image->m_object);
    auto* params = zwp_linux_dmabuf_v1_create_params(display.Dmabuf());
    bool complete = true;
    for (int i = 0; i < gbm_bo_get_plane_count(image->m_object); ++i) {
        auto const& plane = image->m_planes.emplace_back(gbm_bo_get_fd_for_plane(image->m_object, i),
            gbm_bo_get_offset(image->m_object, i), gbm_bo_get_stride_for_plane(image->m_object, i));
        if (plane.file < 0) {
            complete = false;
            break;
        }
        zwp_linux_buffer_params_v1_add(params, plane.file, std::uint32_t(i), plane.offset, plane.stride,
            std::uint32_t(image->m_modifier >> 32), std::uint32_t(image->m_modifier));
    }
    if (complete)
        image->m_buffer = zwp_linux_buffer_params_v1_create_immed(params, size.width(), size.height(), fourcc, 0);
    zwp_linux_buffer_params_v1_destroy(params);
    return complete ? std::move(image) : nullptr;
}

#else

GraphicsImage::~GraphicsImage() = default;
GraphicsMemory::~GraphicsMemory() = default;
std::unique_ptr<GraphicsMemory> GraphicsMemory::Open(dev_t) { return nullptr; }
std::unique_ptr<GraphicsImage> GraphicsMemory::Allocate(CaptureDisplay const&, QSize, std::uint32_t, std::span<std::uint64_t const>) const { return nullptr; }

#endif

}
