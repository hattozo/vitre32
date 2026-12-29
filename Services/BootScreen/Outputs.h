// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Scene.h"

#include <functional>
#include <list>
#include <memory>
#include <set>
#include <sys/types.h>

namespace Vitre::Boot {

// All monitors at all graphics cards, drawn on without any driver of OpenGL. The first
// "card" is only what the firmware has set up; it goes away once the real driver is there.
class Outputs {
public:
    // `devices` is /dev, which is elsewhere after the start has gone on to the real disk.
    // `make` makes what one screen of that size shows.
    Outputs(int devices, Pictures const& pictures, std::function<std::unique_ptr<Surface>(int width, int height)> make)
        : m_devices(devices)
        , m_pictures(pictures)
        , m_make(std::move(make))
    {
    }
    ~Outputs() { Close(); }

    void Look(); // for new cards and monitors
    void Draw(int milliseconds);
    bool HasCard() const { return !m_cards.empty(); }
    bool HasScreen() const; // on which something can be seen
    void DrawEnd();
    void Release();       // lets others draw, but keeps what is there
    bool Resume();        // and back again
    bool IsReplaced();    // somebody else has drawn on all of them since
    void Close();

private:
    struct Output {
        std::uint32_t connector { 0 };
        std::uint32_t crtc { 0 };
        std::uint32_t buffer { 0 };
        std::uint32_t handle { 0 };
        std::uint32_t pitch { 0 };
        std::size_t size { 0 };
        std::uint8_t* memory { nullptr };
        std::vector<std::uint8_t> mode; // a drmModeModeInfo
        bool isSet { false };
        std::unique_ptr<Surface> scene;
    };
    struct Card {
        int file { -1 };
        dev_t device { 0 };
        std::list<Output> outputs;
        int looks { 0 };
    };

    void Look(Card&);
    bool Add(Card&, std::uint32_t connector, std::uint32_t crtc, void const* mode);
    void Show(Card&, Output&);
    void Close(Card&);

    int m_devices;
    Pictures const& m_pictures;
    std::function<std::unique_ptr<Surface>(int, int)> m_make;
    std::list<Card> m_cards;
    bool m_isReleased { false };
};

}
