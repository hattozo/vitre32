// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Vitre {

// Wine shows message boxes without a sound. This recognizes them by their icon,
// which is that of Windows: see WineStyle/OwnWine.h.
class MessageSounds {
public:
    // The event that a message box stands for, such as "SystemQuestion", or
    // nothing if the picture shows none.
    char const* EventFor(wlr_renderer*, wlr_surface*);
    // The same for pixels, row by row.
    char const* EventFor(std::span<std::uint32_t const> pixels, int width, int height);

private:
    struct Icon {
        char const* event;
        struct Pixel {
            int x;
            int y;
            std::uint32_t color;
        };
        std::vector<Pixel> pixels; // those that aren't transparent, well mixed
    };
    void Load();

    std::vector<Icon> m_icons;
    bool m_loaded { false };
};

}
