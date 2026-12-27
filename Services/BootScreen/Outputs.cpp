// SPDX-License-Identifier: BSD-2-Clause
#include "Outputs.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

namespace Vitre::Boot {

template<typename T, void (*Free)(T*)>
struct Deleter {
    void operator()(T* thing) const { Free(thing); }
};
using Resources = std::unique_ptr<drmModeRes, Deleter<drmModeRes, drmModeFreeResources>>;
using Connector = std::unique_ptr<drmModeConnector, Deleter<drmModeConnector, drmModeFreeConnector>>;
using Encoder = std::unique_ptr<drmModeEncoder, Deleter<drmModeEncoder, drmModeFreeEncoder>>;
using Crtc = std::unique_ptr<drmModeCrtc, Deleter<drmModeCrtc, drmModeFreeCrtc>>;

static constexpr int s_mostCards = 8;

static int RefreshOf(drmModeModeInfo const& mode)
{
    return mode.htotal && mode.vtotal ? int((std::int64_t(mode.clock) * 1000000 / mode.htotal + mode.vtotal / 2) / mode.vtotal) : 0;
}

// The one of the session, or what the monitor prefers
static drmModeModeInfo const* Choose(drmModeConnector const& connector, Pictures const& pictures)
{
    auto const* first = connector.modes;
    auto const* end = first + connector.count_modes;
    auto const name = std::string(drmModeGetConnectorTypeName(connector.connector_type) ? drmModeGetConnectorTypeName(connector.connector_type) : "Unknown") + "-" + std::to_string(connector.connector_type_id);
    if (auto const wanted = pictures.modes.find(name); wanted != pictures.modes.end()) {
        auto const found = std::find_if(first, end, [&](auto const& mode) {
            return mode.hdisplay == wanted->second.width && mode.vdisplay == wanted->second.height && std::abs(RefreshOf(mode) - wanted->second.refresh) < 50 && !(mode.flags & DRM_MODE_FLAG_INTERLACE);
        });
        if (found != end)
            return found;
    }
    auto const preferred = std::find_if(first, end, [](auto const& mode) { return mode.type & DRM_MODE_TYPE_PREFERRED; });
    return preferred != end ? preferred : first;
}

void Outputs::Look()
{
    // What is gone, or has become another one
    std::erase_if(m_cards, [&](Card& card) {
        for (int i = 0; i < s_mostCards; ++i) {
            struct stat info {};
            if (::fstatat(m_devices, ("dri/card" + std::to_string(i)).c_str(), &info, 0) == 0 && info.st_rdev == card.device)
                return false;
        }
        Close(card);
        return true;
    });
    for (int i = 0; i < s_mostCards; ++i) {
        auto const name = "dri/card" + std::to_string(i);
        struct stat info {};
        if (::fstatat(m_devices, name.c_str(), &info, 0) != 0 || std::ranges::any_of(m_cards, [&](auto const& card) { return card.device == info.st_rdev; }))
            continue;
        int const file = ::openat(m_devices, name.c_str(), O_RDWR | O_CLOEXEC | O_NOCTTY);
        if (file < 0)
            continue;
        m_cards.push_back({ file, info.st_rdev, {}, 0 });
    }
    for (auto& card : m_cards) {
        // Monitors can take some seconds to appear, but asking for them is slow.
        if (card.outputs.empty() && card.looks++ % 5 == 0)
            Look(card);
    }
}

void Outputs::Look(Card& card)
{
    std::uint64_t canDraw = 0;
    if (drmGetCap(card.file, DRM_CAP_DUMB_BUFFER, &canDraw) != 0 || !canDraw)
        return;
    // Whoever opens a card first is its master.
    if (!drmIsMaster(card.file) && drmSetMaster(card.file) != 0)
        return;
    Resources const resources(drmModeGetResources(card.file));
    if (!resources)
        return;
    std::set<std::uint32_t> used;
    for (int i = 0; i < resources->count_connectors; ++i) {
        Connector const connector(drmModeGetConnector(card.file, resources->connectors[i]));
        if (!connector || connector->connection != DRM_MODE_CONNECTED || connector->count_modes == 0)
            continue;
        std::uint32_t crtc = 0;
        for (int j = 0; j < connector->count_encoders && !crtc; ++j) {
            Encoder const encoder(drmModeGetEncoder(card.file, connector->encoders[j]));
            if (!encoder)
                continue;
            // The one that it has already saves the monitor a change.
            if (encoder->encoder_id == connector->encoder_id && encoder->crtc_id && !used.contains(encoder->crtc_id))
                crtc = encoder->crtc_id;
            for (int k = 0; k < resources->count_crtcs && !crtc; ++k) {
                if ((encoder->possible_crtcs & (1u << k)) && !used.contains(resources->crtcs[k]))
                    crtc = resources->crtcs[k];
            }
        }
        if (crtc && Add(card, connector->connector_id, crtc, Choose(*connector, m_pictures)))
            used.insert(crtc);
    }
}

bool Outputs::Add(Card& card, std::uint32_t connector, std::uint32_t crtc, void const* chosen)
{
    auto const& mode = *static_cast<drmModeModeInfo const*>(chosen);
    Output output { connector, crtc, 0, 0, 0, 0, nullptr, {}, false, Scene(m_pictures, mode.hdisplay, mode.vdisplay) };
    output.mode.resize(sizeof mode);
    std::memcpy(output.mode.data(), &mode, sizeof mode);
    std::uint64_t size = 0;
    if (drmModeCreateDumbBuffer(card.file, mode.hdisplay, mode.vdisplay, 32, 0, &output.handle, &output.pitch, &size) != 0) {
        std::fprintf(stderr, "BootScreen: no buffer: %s\n", std::strerror(errno));
        return false;
    }
    std::uint32_t const handles[4] { output.handle }, pitches[4] { output.pitch }, offsets[4] {};
    std::uint64_t offset = 0;
    void* memory = MAP_FAILED;
    if (drmModeAddFB2(card.file, mode.hdisplay, mode.vdisplay, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &output.buffer, 0) == 0 && drmModeMapDumbBuffer(card.file, output.handle, &offset) == 0)
        memory = ::mmap(nullptr, std::size_t(size), PROT_READ | PROT_WRITE, MAP_SHARED, card.file, off_t(offset));
    if (memory == MAP_FAILED) {
        std::fprintf(stderr, "BootScreen: a buffer cannot be used: %s\n", std::strerror(errno));
        if (output.buffer)
            drmModeRmFB(card.file, output.buffer);
        drmModeDestroyDumbBuffer(card.file, output.handle);
        return false;
    }
    output.memory = static_cast<std::uint8_t*>(memory);
    output.size = std::size_t(size);
    card.outputs.push_back(std::move(output));
    return true;
}

void Outputs::Show(Card& card, Output& output)
{
    auto const& scene = output.scene;
    for (int row = scene.FirstRow(); row <= scene.LastRow(); ++row)
        std::memcpy(output.memory + std::size_t(row) * output.pitch, scene.Pixels().data() + std::ptrdiff_t(row) * scene.Width(), std::size_t(scene.Width()) * 4);
    if (!output.isSet) {
        drmModeModeInfo mode;
        std::memcpy(&mode, output.mode.data(), sizeof mode);
        if (drmModeSetCrtc(card.file, output.crtc, output.buffer, 0, 0, &output.connector, 1, &mode) != 0)
            std::fprintf(stderr, "BootScreen: %dx%d: %s\n", mode.hdisplay, mode.vdisplay, std::strerror(errno));
        output.isSet = true; // more tries would not help
    }
    // Some drivers only look when they are told.
    drmModeClip area { 0, std::uint16_t(scene.FirstRow()), std::uint16_t(scene.Width()), std::uint16_t(scene.LastRow() + 1) };
    drmModeDirtyFB(card.file, output.buffer, &area, 1);
}

bool Outputs::HasScreen() const
{
    return std::ranges::any_of(m_cards, [](auto const& card) { return !card.outputs.empty(); });
}

void Outputs::Draw(int milliseconds)
{
    for (auto& card : m_cards) {
        for (auto& output : card.outputs) {
            if (output.scene.Draw(milliseconds))
                Show(card, output);
        }
    }
}

void Outputs::DrawEnd()
{
    for (auto& card : m_cards) {
        for (auto& output : card.outputs) {
            output.scene.DrawEnd();
            Show(card, output);
        }
    }
}

void Outputs::Release()
{
    m_isReleased = true;
    for (auto& card : m_cards)
        drmDropMaster(card.file);
}

bool Outputs::Resume()
{
    m_isReleased = false;
    bool isOurs = true;
    for (auto& card : m_cards) {
        isOurs = drmSetMaster(card.file) == 0 && isOurs;
        for (auto& output : card.outputs)
            output.isSet = false;
    }
    return isOurs;
}

bool Outputs::IsReplaced()
{
    for (auto& card : m_cards) {
        for (auto& output : card.outputs) {
            Crtc const crtc(drmModeGetCrtc(card.file, output.crtc));
            if (crtc && crtc->buffer_id == output.buffer)
                return false;
        }
    }
    return true;
}

void Outputs::Close(Card& card)
{
    for (auto& output : card.outputs)
        ::munmap(output.memory, output.size);
    // The kernel frees the rest.
    if (card.file >= 0)
        ::close(card.file);
    card.file = -1;
    card.outputs.clear();
}

void Outputs::Close()
{
    for (auto& card : m_cards)
        Close(card);
    m_cards.clear();
}

}
