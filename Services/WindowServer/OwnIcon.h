// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace Vitre {

// What a window itself says that it looks like (_NET_WM_ICON). Programs of Wine have no
// .desktop file that would tell.
class OwnIcon {
public:
    struct Picture {
        int width { 0 };
        int height { 0 };
        std::vector<std::uint32_t> pixels; // premultiplied
        bool operator==(Picture const&) const = default;
    };

    OwnIcon() = default;
    // The property: width, height and that many pixels, once for each size. It comes from
    // any program, so that nothing of it can be relied on.
    explicit OwnIcon(std::span<std::uint32_t const> property);

    bool IsEmpty() const { return m_pictures.empty(); }
    std::vector<Picture> const& Pictures() const { return m_pictures; } // the smallest one first
    // The one that looks best at this size, as a square. Empty without any.
    std::vector<std::uint32_t> At(int size) const;
    bool operator==(OwnIcon const&) const = default;

private:
    std::vector<Picture> m_pictures;
};

}
