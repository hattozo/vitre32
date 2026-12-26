// SPDX-License-Identifier: BSD-2-Clause
#include "Image.h"

#include <png.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <bit>
#include <fstream>

namespace Vitre::Import {

static constexpr int MaxSide = 8192;
static constexpr std::size_t MaxFrames = 1000;

// Many pictures in one row can be long, but take no more memory for that.
static constexpr int LongestSide = 32768;
static bool IsPossible(std::int64_t width, std::int64_t height)
{
    return width > 0 && height > 0 && width <= LongestSide && height <= LongestSide && width * height <= std::int64_t(MaxSide) * MaxSide;
}

Image::Image(int w, int h)
    : width(w)
    , height(h)
{
    if (!IsPossible(w, h))
        throw Error("an image has an impossible size");
    pixels.resize(std::size_t(w) * std::size_t(h));
}

static void ReadRunLengths(Bytes const& data, int bits, Image& image, std::vector<std::uint32_t> const& palette)
{
    int x = 0;
    int y = image.height - 1;
    std::size_t at = 0;
    auto const put = [&](unsigned index) {
        if (x < image.width && y >= 0 && index < palette.size())
            image.At(x, y) = palette[index];
        ++x;
    };
    while (y >= 0) {
        int const count = data.U8(at++);
        int const value = data.U8(at++);
        if (count > 0) {
            for (int i = 0; i < count; ++i)
                put(unsigned(bits == 8 ? value : i % 2 ? value & 15 : value >> 4));
        } else if (value == 0) {
            x = 0;
            --y;
        } else if (value == 1) {
            return;
        } else if (value == 2) {
            x += data.U8(at++);
            y -= data.U8(at++);
        } else {
            std::size_t const size = bits == 8 ? std::size_t(value) : std::size_t(value + 1) / 2;
            for (int i = 0; i < value; ++i) {
                int const byte = data.U8(at + std::size_t(bits == 8 ? i : i / 2));
                put(unsigned(bits == 8 ? byte : i % 2 ? byte & 15 : byte >> 4));
            }
            at += (size + 1) & ~std::size_t(1);
        }
    }
}

// Moves the bits of a mask into 0 to 255.
static std::uint32_t Channel(std::uint32_t pixel, std::uint32_t mask)
{
    if (mask == 0)
        return 0;
    int const shift = std::countr_zero(mask);
    std::uint64_t const max = mask >> shift;
    return std::uint32_t(std::uint64_t((pixel & mask) >> shift) * 255 / max);
}

Image ReadDib(Bytes data, bool masked, std::size_t pixels)
{
    std::size_t const header = data.U32(0);
    bool const old = header == 12;
    if (!old && header < 40)
        throw Error("an unknown kind of bitmap");
    int const width = old ? data.U16(4) : data.I32(4);
    std::int64_t rows = old ? data.U16(6) : data.I32(8);
    int const bits = data.U16(old ? 10 : 14);
    std::uint32_t const compression = old ? 0 : data.U32(16);
    bool const topDown = rows < 0;
    rows = topDown ? -rows : rows;
    if (masked)
        rows /= 2;
    if (!IsPossible(width, int(std::min<std::int64_t>(rows, 1 << 30))))
        throw Error("an image has an impossible size");
    Image image(width, int(rows));
    image.depth = bits;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32)
        throw Error("a bitmap has an unknown color depth");

    std::size_t at = header;
    std::uint32_t masks[4] = { 0xff0000, 0xff00, 0xff, bits == 32 ? 0xff000000 : 0 };
    if (bits == 16) {
        masks[0] = 0x7c00;
        masks[1] = 0x3e0;
        masks[2] = 0x1f;
    }
    if (compression == 3) {
        for (int i = 0; i < 3; ++i)
            masks[i] = data.U32(40 + 4 * std::size_t(i));
        if (header == 40)
            at += 12;
        else if (header >= 56)
            masks[3] = data.U32(52);
    }

    std::vector<std::uint32_t> palette;
    if (bits <= 8) {
        std::size_t colors = old ? 0 : data.U32(32);
        if (colors == 0 || colors > (std::size_t(1) << bits))
            colors = std::size_t(1) << bits;
        std::size_t const size = old ? 3 : 4;
        for (std::size_t i = 0; i < colors; ++i, at += size)
            palette.push_back(0xff000000 | std::uint32_t(data.U8(at + 2)) << 16 | std::uint32_t(data.U8(at + 1)) << 8 | data.U8(at));
    } else if (!old) {
        std::size_t const colors = data.U32(32);
        if (colors > 256)
            throw Error("a bitmap has too many colors");
        at += 4 * colors;
    }
    at = std::max(at, pixels);

    if ((compression == 1 && bits == 8) || (compression == 2 && bits == 4)) {
        std::fill(image.pixels.begin(), image.pixels.end(), palette[0]);
        ReadRunLengths(data.From(at), bits, image, palette);
        return image;
    }
    if (compression != 0 && compression != 3)
        throw Error("a bitmap is compressed in an unknown way");

    std::size_t const stride = (std::size_t(width) * std::size_t(bits) + 31) / 32 * 4;
    auto const colors = data.Slice(at, stride * std::size_t(rows));
    bool hasAlpha = false;
    for (int y = 0; y < image.height; ++y) {
        auto const row = colors.Slice(stride * std::size_t(topDown ? y : image.height - 1 - y), stride);
        for (int x = 0; x < width; ++x) {
            auto const column = std::size_t(x);
            auto& pixel = image.At(x, y);
            if (bits <= 8) {
                std::size_t const perByte = 8 / std::size_t(bits);
                int const shift = 8 - bits - int(column % perByte) * bits;
                std::size_t const index = std::size_t(row.U8(column / perByte) >> shift) & ((std::size_t(1) << bits) - 1);
                pixel = index < palette.size() ? palette[index] : 0xff000000;
            } else if (bits == 24) {
                pixel = 0xff000000 | std::uint32_t(row.U8(3 * column + 2)) << 16 | std::uint32_t(row.U8(3 * column + 1)) << 8 | row.U8(3 * column);
            } else {
                std::uint32_t const raw = bits == 16 ? row.U16(2 * column) : row.U32(4 * column);
                std::uint32_t const alpha = Channel(raw, masks[3]);
                hasAlpha = hasAlpha || alpha != 0;
                pixel = alpha << 24 | Channel(raw, masks[0]) << 16 | Channel(raw, masks[1]) << 8 | Channel(raw, masks[2]);
            }
        }
    }
    // Usually, the fourth byte is unused.
    if ((bits == 16 || bits == 32) && !hasAlpha) {
        for (auto& pixel : image.pixels)
            pixel |= 0xff000000;
    }

    if (masked && !hasAlpha) {
        std::size_t const maskStride = (std::size_t(width) + 31) / 32 * 4;
        auto const mask = data.Slice(at + stride * std::size_t(rows), maskStride * std::size_t(rows));
        for (int y = 0; y < image.height; ++y) {
            auto const row = mask.Slice(maskStride * std::size_t(image.height - 1 - y), maskStride);
            for (int x = 0; x < width; ++x) {
                if (!(row.U8(std::size_t(x) / 8) >> (7 - x % 8) & 1))
                    continue;
                // Windows inverts the screen where the color isn't black, such
                // as for the text cursor. Black is the closest to that. Icons with
                // colors only have leftovers there.
                auto& pixel = image.At(x, y);
                pixel = bits == 1 && pixel & 0xffffff ? 0xff000000 : 0;
            }
        }
    }
    return image;
}

Image ReadBmp(Bytes data)
{
    if (!data.StartsWith("BM"))
        throw Error("not a bitmap file");
    std::size_t const pixels = data.U32(10);
    return ReadDib(data.From(14), false, pixels > 14 ? pixels - 14 : 0);
}

Image ReadPng(Bytes data)
{
    png_image png {};
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&png, data.Data(), data.Size()))
        throw Error("a PNG image is broken");
    png.format = PNG_FORMAT_BGRA;
    if (png.width > unsigned(LongestSide) || png.height > unsigned(LongestSide) || !IsPossible(int(png.width), int(png.height))) {
        png_image_free(&png);
        throw Error("an image has an impossible size");
    }
    Image image(int(png.width), int(png.height));
    if (!png_image_finish_read(&png, nullptr, image.pixels.data(), 0, nullptr))
        throw Error("a PNG image is broken");
    return image;
}

void WritePng(Image const& image, std::filesystem::path const& path)
{
    png_image png {};
    png.version = PNG_IMAGE_VERSION;
    png.width = png_uint_32(image.width);
    png.height = png_uint_32(image.height);
    png.format = PNG_FORMAT_BGRA;
    if (!png_image_write_to_file(&png, path.c_str(), 0, image.pixels.data(), 0, nullptr))
        throw Error("could not write " + path.string());
}

static Image ReadIconImage(Bytes data) { return data.StartsWith("\x89PNG") ? ReadPng(data) : ReadDib(data, true); }

std::vector<Image> ReadGroup(PortableExecutable const& file, PortableExecutable::Name const& name, bool cursor)
{
    using PE = PortableExecutable;
    std::vector<Image> images;
    auto const group = file.Find({ std::uint32_t(cursor ? PE::GroupCursor : PE::GroupIcon), {} }, name);
    if (!group)
        return images;
    for (std::size_t i = 0; i < group->U16(4); ++i) {
        auto const data = file.Find({ std::uint32_t(cursor ? PE::Cursor : PE::Icon), {} }, { group->U16(6 + 14 * i + 12), {} });
        if (!data)
            continue;
        images.push_back(ReadIconImage(cursor ? data->From(4) : *data));
        if (cursor) {
            images.back().hotX = data->U16(0);
            images.back().hotY = data->U16(2);
        }
    }
    return images;
}

std::vector<Image> ReadIco(Bytes data)
{
    int const type = data.U16(2);
    if (data.U16(0) != 0 || (type != 1 && type != 2))
        throw Error("not an icon file");
    std::vector<Image> images;
    for (std::size_t i = 0; i < data.U16(4); ++i) {
        std::size_t const entry = 6 + 16 * i;
        images.push_back(ReadIconImage(data.Slice(data.U32(entry + 12), data.U32(entry + 8))));
        if (type == 2) {
            images.back().hotX = data.U16(entry + 4);
            images.back().hotY = data.U16(entry + 6);
        }
    }
    return images;
}

Animation ReadAni(Bytes data)
{
    if (!data.StartsWith("RIFF") || !data.From(8).StartsWith("ACON"))
        throw Error("not an animated cursor");
    std::vector<std::vector<Image>> images;
    std::vector<std::uint32_t> rates;
    std::vector<std::uint32_t> sequence;
    std::uint32_t defaultRate = 10;

    auto const read = [&](auto const& self, Bytes chunks, bool frames) -> void {
        for (std::size_t at = 0; at + 8 <= chunks.Size();) {
            std::size_t const size = chunks.U32(at + 4);
            auto const name = chunks.From(at);
            auto const body = chunks.Slice(at + 8, size);
            if (name.StartsWith("LIST") && body.StartsWith("fram") && !frames) {
                self(self, body.From(4), true);
            } else if (name.StartsWith("icon") && frames) {
                if (images.size() == MaxFrames)
                    throw Error("a cursor has too many frames");
                images.push_back(ReadIco(body));
            } else if (name.StartsWith("anih")) {
                defaultRate = body.U32(28);
            } else if (name.StartsWith("rate") || name.StartsWith("seq ")) {
                auto& list = name.StartsWith("rate") ? rates : sequence;
                for (std::size_t i = 0; i + 4 <= size && list.size() < MaxFrames; i += 4)
                    list.push_back(body.U32(i));
            }
            at += 8 + size + size % 2;
        }
    };
    read(read, data.From(12), false);

    Animation animation;
    std::size_t const steps = sequence.empty() ? images.size() : sequence.size();
    for (std::size_t i = 0; i < steps; ++i) {
        std::size_t const frame = sequence.empty() ? i : sequence[i];
        if (frame >= images.size())
            throw Error("a cursor refers to a missing frame");
        // In sixtieths of a second.
        std::uint32_t const rate = std::min(i < rates.size() ? rates[i] : defaultRate, 3600u);
        animation.frames.push_back({ images[frame], int(rate * 1000 / 60) });
    }
    if (animation.frames.empty())
        throw Error("a cursor has no frames");
    return animation;
}

Image const* Best(std::vector<Image> const& images, int size)
{
    Image const* best = nullptr;
    for (auto const& image : images) {
        if (image.width == size && image.height == size && (!best || image.depth > best->depth))
            best = &image;
    }
    return best;
}

Image WithShadow(Image const& image)
{
    // The values are those of the older project Vitre.
    static constexpr int room = 6;
    static constexpr int offsetX = 3;
    static constexpr int offsetY = 1;
    static constexpr double opacity = 0.32;
    static constexpr double sigma = 1.2;
    static constexpr int reach = 4;

    std::array<double, 2 * reach + 1> weights {};
    double sum = 0;
    for (int i = -reach; i <= reach; ++i)
        sum += weights[std::size_t(i + reach)] = std::exp(-i * i / (2 * sigma * sigma));
    int const width = image.width + 2 * room;
    int const height = image.height + 2 * room;
    auto const alphaAt = [&](int x, int y) {
        bool const inside = x >= 0 && y >= 0 && x < image.width && y < image.height;
        return inside ? double(image.At(x, y) >> 24) : 0.0;
    };
    Image result(width, height);
    result.depth = image.depth;
    result.hotX = image.hotX + room;
    result.hotY = image.hotY + room;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double blurred = 0;
            for (int j = -reach; j <= reach; ++j) {
                for (int i = -reach; i <= reach; ++i)
                    blurred += weights[std::size_t(i + reach)] * weights[std::size_t(j + reach)] * alphaAt(x - room - offsetX + i, y - room - offsetY + j);
            }
            double const shadow = blurred / (sum * sum) * opacity;
            double const own = alphaAt(x - room, y - room);
            double const alpha = own + shadow * (255 - own) / 255;
            if (alpha < 0.5)
                continue;
            auto const pixel = own > 0 ? image.At(x - room, y - room) : 0;
            // The shadow below is black, and colors are not premultiplied.
            auto const mixed = [&](int shift) { return std::uint32_t(std::lround((pixel >> shift & 0xff) * own / alpha)) << shift; };
            result.At(x, y) = std::uint32_t(std::lround(alpha)) << 24 | mixed(16) | mixed(8) | mixed(0);
        }
    }
    return result;
}

void WriteXcursor(Animation const& animation, std::filesystem::path const& path)
{
    std::string out;
    auto const add = [&](std::string& to, std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8)
            to += char(value >> shift & 0xff);
    };
    // The size that programs ask for by default is 24. The images are larger,
    // which only their borders make up for.
    static constexpr std::uint32_t nominal = 24;

    std::vector<std::pair<std::uint32_t, std::string>> chunks;
    for (int scale : { 1, 2 }) {
        for (auto const& frame : animation.frames) {
            auto const* image = Best(frame.images, 32);
            if (!image && !frame.images.empty())
                image = &frame.images.front();
            if (!image)
                throw Error("a cursor has no image");
            std::string chunk;
            for (auto const value : { 36u, 0xfffd0002u, nominal * unsigned(scale), 1u, unsigned(image->width * scale), unsigned(image->height * scale),
                     unsigned(std::clamp(image->hotX, 0, image->width - 1) * scale), unsigned(std::clamp(image->hotY, 0, image->height - 1) * scale), unsigned(frame.milliseconds) })
                add(chunk, value);
            for (int y = 0; y < image->height * scale; ++y) {
                for (int x = 0; x < image->width * scale; ++x) {
                    auto const pixel = image->At(x / scale, y / scale);
                    auto const alpha = pixel >> 24;
                    auto const premultiplied = [&](int shift) { return ((pixel >> shift & 0xff) * alpha + 127) / 255 << shift; };
                    add(chunk, alpha << 24 | premultiplied(16) | premultiplied(8) | premultiplied(0));
                }
            }
            chunks.emplace_back(nominal * unsigned(scale), std::move(chunk));
        }
    }

    out = "Xcur";
    add(out, 16);
    add(out, 0x10000);
    add(out, std::uint32_t(chunks.size()));
    std::size_t position = 16 + 12 * chunks.size();
    for (auto const& [size, chunk] : chunks) {
        add(out, 0xfffd0002);
        add(out, size);
        add(out, std::uint32_t(position));
        position += chunk.size();
    }
    for (auto const& [size, chunk] : chunks)
        out += chunk;
    std::ofstream file(path, std::ios::binary);
    if (!file.write(out.data(), std::streamsize(out.size())).flush())
        throw Error("could not write " + path.string());
}

}
