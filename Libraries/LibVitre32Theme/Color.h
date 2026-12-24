// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Vitre32 {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t r { 0 };
    std::uint8_t g { 0 };
    std::uint8_t b { 0 };
    std::uint8_t a { 255 };

    // Accepts #rgb, #rrggbb, #rrggbbaa and the few CSS names that SerenityOS
    // themes use.
    static std::optional<Color> Parse(std::string_view);
    std::string ToString() const;

    static constexpr Color FromRgb(std::uint32_t rgb)
    {
        return { std::uint8_t(rgb >> 16), std::uint8_t(rgb >> 8), std::uint8_t(rgb), 255 };
    }

    constexpr std::uint32_t ToArgb32() const
    {
        return std::uint32_t(a) << 24 | std::uint32_t(r) << 16 | std::uint32_t(g) << 8 | b;
    }

    Color Darkened(float amount = 0.5f) const;
    Color Lightened(float amount = 1.2f) const;
    Color ToGrayscale() const;
    Color MixedWith(Color other, float weight) const;

    bool operator==(Color const&) const = default;
};

}
