// SPDX-License-Identifier: BSD-2-Clause
#include "Image.h"

namespace Vitre::Import {

// "A8": six numbers (a mark, the size, bits, 1, and how many bytes follow the colors),
// 256 colors and then the points, from the bottom row on. These are packed like those of
// a bitmap: how often and what, or 0 and a number, which is 0 at the end of a row, 1 at
// the end of all, 2 before a jump, or else two more than the points that follow as they are.
PackedTexture ReadPackedTexture(Bytes data)
{
    static constexpr std::uint32_t mark = 0xa0a1a2a3;
    static constexpr std::size_t header = 24, colors = 256 * 4;
    if (data.U32(0) != mark || data.U32(12) != 8)
        throw Error("this is no packed texture");
    auto const width = data.U32(4), height = data.U32(8);
    if (width < 1 || height < 1 || width > 1024 || height > 1024)
        throw Error("a packed texture has an impossible size");
    PackedTexture result;
    result.colors = Image(256, 1);
    for (std::size_t i = 0; i < 256; ++i)
        result.colors.pixels[i] = data.U32(header + i * 4);
    result.places = Image(int(width), int(height));
    std::fill(result.places.pixels.begin(), result.places.pixels.end(), 0xff000000);
    std::size_t const size = std::size_t(width) * height;
    std::size_t at = 0; // from the lower left
    auto const put = [&](std::uint8_t value) {
        if (at < size)
            result.places.At(int(at % width), int(height - 1 - at / width)) = 0xff000000U | value * 0x010101U;
        ++at;
    };
    for (std::size_t i = header + colors; at < size && i + 2 <= data.Size();) {
        auto const count = data.U8(i), value = data.U8(i + 1);
        i += 2;
        if (count > 0) {
            for (int k = 0; k < count; ++k)
                put(value);
        } else if (value == 0) {
            at = (at / width + 1) * width;
        } else if (value == 1) {
            break;
        } else if (value == 2) {
            at += data.U8(i) + std::size_t(data.U8(i + 1)) * width;
            i += 2;
        } else {
            for (int k = 0; k < value - 2; ++k)
                put(data.U8(i++));
        }
    }
    result.picture = Image(int(width), int(height));
    for (std::size_t i = 0; i < size; ++i)
        result.picture.pixels[i] = result.colors.pixels[result.places.pixels[i] & 255];
    return result;
}

}
