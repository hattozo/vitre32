// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QSize>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <sys/types.h>

struct gbm_bo;
struct gbm_device;
struct wl_buffer;

namespace Vitre {

class CaptureDisplay;

// An image in the memory of a graphics card, which other programs can use there
// without copying it.
class GraphicsImage {
public:
    struct Plane {
        int file { -1 };
        std::uint32_t offset { 0 };
        std::uint32_t stride { 0 };
    };

    ~GraphicsImage();
    GraphicsImage(GraphicsImage const&) = delete;
    GraphicsImage& operator=(GraphicsImage const&) = delete;

    std::uint64_t Modifier() const { return m_modifier; }
    std::vector<Plane> const& Planes() const { return m_planes; }
    wl_buffer* Buffer() const { return m_buffer; }

private:
    friend class GraphicsMemory;
    GraphicsImage() = default;

    gbm_bo* m_object { nullptr };
    std::uint64_t m_modifier { 0 };
    std::vector<Plane> m_planes;
    wl_buffer* m_buffer { nullptr };
};

// The memory of the card that the compositor draws with.
class GraphicsMemory {
public:
    // Null if it can't be used, or if this was built without gbm.
    static std::unique_ptr<GraphicsMemory> Open(dev_t);
    ~GraphicsMemory();
    GraphicsMemory(GraphicsMemory const&) = delete;
    GraphicsMemory& operator=(GraphicsMemory const&) = delete;

    dev_t Device() const { return m_number; }
    // The driver picks one of the modifiers. Null if it fails.
    std::unique_ptr<GraphicsImage> Allocate(CaptureDisplay const&, QSize, std::uint32_t fourcc, std::span<std::uint64_t const> modifiers) const;

private:
    GraphicsMemory() = default;

    dev_t m_number { 0 };
    int m_file { -1 };
    gbm_device* m_device { nullptr };
};

}
