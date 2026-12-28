// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortableExecutable.h"

#include <filesystem>

namespace Vitre::Import {

struct Image {
    int width { 0 };
    int height { 0 };
    std::vector<std::uint32_t> pixels; // 0xAARRGGBB, not premultiplied
    int depth { 32 };                  // bits per pixel it was stored with
    int hotX { 0 };                    // of cursors
    int hotY { 0 };

    Image() = default;
    Image(int w, int h);
    std::uint32_t& At(int x, int y) { return pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
    std::uint32_t At(int x, int y) const { return pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
};

// All of these throw Error.

// A bitmap without its file header, as in resources. `masked`: one of an icon,
// with half of its height used by the mask. `pixels` is where these begin at the
// earliest, as files can have a gap before them.
Image ReadDib(Bytes, bool masked = false, std::size_t pixels = 0);
Image ReadBmp(Bytes);
Image ReadPng(Bytes);
// One of the 3D Maze, which packs them in a way of its own
struct PackedTexture {
    Image picture;
    Image places; // the number of the color of each point, as gray
    Image colors; // all 256, beside each other
};
PackedTexture ReadPackedTexture(Bytes);
// With a soft shadow to the lower right, and room for it on all sides.
Image WithShadow(Image const&);
void WritePng(Image const&, std::filesystem::path const&);

// All sizes and color depths of an icon or cursor.
std::vector<Image> ReadGroup(PortableExecutable const&, PortableExecutable::Name const&, bool cursor);
std::vector<Image> ReadIco(Bytes); // or .cur

struct Animation {
    struct Frame {
        std::vector<Image> images;
        int milliseconds { 0 };
    };
    std::vector<Frame> frames;
};
Animation ReadAni(Bytes);

// The one with the most colors of this size, or null.
Image const* Best(std::vector<Image> const&, int size);

void WriteXcursor(Animation const&, std::filesystem::path const&);

}
