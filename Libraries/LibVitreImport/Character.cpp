// SPDX-License-Identifier: BSD-2-Clause
#include "Character.h"

#include <array>
#include <map>

namespace Vitre::Import {

namespace {

// Reads one after the other. Bytes checks each step.
class Reader {
public:
    explicit Reader(Bytes data, std::size_t at = 0)
        : m_data(data)
        , m_at(at)
    {
    }
    std::uint8_t U8() { return m_data.U8(Step(1)); }
    std::uint16_t U16() { return m_data.U16(Step(2)); }
    std::uint32_t U32() { return m_data.U32(Step(4)); }
    int I16() { return std::int16_t(U16()); }
    void Skip(std::size_t size) { (void)m_data.Slice(Step(size), size); }
    Bytes Take(std::size_t size) { return m_data.Slice(Step(size), size); }
    std::string Text()
    {
        std::size_t const units = U32();
        if (units == 0)
            return {};
        if (units > 65536)
            throw Error("a text is too long");
        return FromUtf16(m_data, Step(2 * units + 2), units);
    }

private:
    std::size_t Step(std::size_t size)
    {
        auto const at = m_at;
        m_at += size;
        return at;
    }
    Bytes m_data;
    std::size_t m_at;
};

struct Place {
    std::uint32_t offset;
    std::uint32_t size;
};

Place ReadPlace(Reader& reader)
{
    auto const offset = reader.U32();
    return { offset, reader.U32() };
}

// Bits, from the lowest of each byte on
class Bits {
public:
    explicit Bits(Bytes data)
        : m_data(data)
    {
    }
    std::uint32_t Get(int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i, ++m_at)
            value |= std::uint32_t(m_data.U8(m_at / 8) >> (m_at % 8) & 1) << i;
        return value;
    }

private:
    Bytes m_data;
    std::size_t m_at { 0 };
};

constexpr int s_largest = 1024;       // points in each direction
constexpr std::size_t s_most = 20000; // pictures, motions or sounds

}

std::vector<std::uint8_t> UnpackCharacterData(Bytes data, std::size_t size)
{
    std::vector<std::uint8_t> result;
    result.reserve(size);
    if (data.U8(0) != 0)
        throw Error("a picture is packed in an unknown way");
    Bits bits(data.From(1));
    static constexpr std::array<std::pair<int, std::uint32_t>, 4> distances { { { 6, 1 }, { 9, 65 }, { 12, 577 }, { 20, 4673 } } };
    while (result.size() < size) {
        if (!bits.Get(1)) {
            result.push_back(std::uint8_t(bits.Get(8)));
            continue;
        }
        // How far back it is, and how long
        std::size_t kind = 0;
        while (kind < 3 && bits.Get(1))
            ++kind;
        auto const raw = bits.Get(distances[kind].first);
        if (kind == 3 && raw == 0xfffff)
            break;
        std::size_t const distance = raw + distances[kind].second;
        int more = 0;
        while (bits.Get(1)) {
            if (++more > 11)
                throw Error("a picture is broken");
        }
        std::size_t const length = (kind == 3 ? 3u : 2u) + (1u << more) - 1 + bits.Get(more);
        if (distance > result.size() || length > size - result.size())
            throw Error("a picture is broken");
        for (std::size_t i = 0; i < length; ++i)
            result.push_back(result[result.size() - distance]);
    }
    if (result.size() != size)
        throw Error("a picture ends too early");
    return result;
}

Character ReadCharacter(Bytes data)
{
    Reader head(data);
    if (head.U32() != 0xabcdabc3)
        throw Error("this is no figure of Microsoft Agent");
    auto const about = ReadPlace(head);
    auto const motions = ReadPlace(head);
    auto const pictures = ReadPlace(head);
    auto const sounds = ReadPlace(head);

    Character character;
    Reader info(data, about.offset);
    info.Skip(4); // the version
    auto const names = ReadPlace(info);
    info.Skip(16);
    character.width = info.U16();
    character.height = info.U16();
    if (character.width < 1 || character.height < 1 || character.width > s_largest || character.height > s_largest)
        throw Error("the figure has an impossible size");
    auto const clear = info.U8();
    auto const flags = info.U32();
    info.Skip(4);
    if (flags & 0x20) { // how it speaks
        info.Skip(16 + 16 + 4 + 2);
        if (info.U8()) {
            info.Skip(2);
            (void)info.Text();
            info.Skip(4);
            (void)info.Text();
        }
    }
    if (flags & 0x200) { // its balloon
        info.Skip(2 + 12);
        (void)info.Text();
        info.Skip(4 + 4 + 2);
    }
    auto const colors = info.U32();
    if (colors > 256)
        throw Error("the figure has too many colors");
    std::array<std::uint32_t, 256> palette {};
    for (std::uint32_t i = 0; i < colors; ++i)
        palette[i] = 0xff000000 | (info.U32() & 0xffffff);

    // In English, or else in the first language
    Reader name(data, names.offset);
    int const languages = name.U16();
    for (int i = 0; i < languages; ++i) {
        auto const language = name.U16();
        auto title = name.Text();
        auto text = name.Text();
        (void)name.Text();
        if (i == 0 || language == 0x409) {
            character.name = std::move(title);
            character.description = std::move(text);
        }
    }

    // The pictures from the bottom up, one byte for each point
    struct Part {
        int width;
        int height;
        std::vector<std::uint8_t> points;
    };
    Reader pictureList(data, pictures.offset);
    std::size_t const count = pictureList.U32();
    if (count > s_most)
        throw Error("the figure has too many pictures");
    std::vector<Part> parts;
    parts.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto const place = ReadPlace(pictureList);
        pictureList.Skip(4);
        Reader reader(data.Slice(place.offset, place.size));
        reader.Skip(1);
        Part part;
        part.width = reader.U16();
        part.height = reader.U16();
        if (part.width < 1 || part.height < 1 || part.width > s_largest || part.height > s_largest)
            throw Error("a picture has an impossible size");
        bool const isPacked = reader.U8();
        auto const packed = reader.Take(reader.U32());
        auto const size = std::size_t((part.width + 3) & ~3) * std::size_t(part.height);
        if (isPacked) {
            part.points = UnpackCharacterData(packed, size);
        } else {
            auto const plain = packed.Slice(0, size);
            part.points.assign(plain.Data(), plain.Data() + size);
        }
        parts.push_back(std::move(part));
    }

    Reader soundList(data, sounds.offset);
    std::size_t const soundCount = soundList.U32();
    if (soundCount > s_most)
        throw Error("the figure has too many sounds");
    for (std::size_t i = 0; i < soundCount; ++i) {
        auto const place = ReadPlace(soundList);
        soundList.Skip(4);
        character.sounds.push_back(data.Slice(place.offset, place.size));
    }

    // Many frames are the same, or put together from the same parts.
    struct Placed {
        std::uint32_t part;
        int x;
        int y;
        auto operator<=>(Placed const&) const = default;
    };
    std::map<std::vector<Placed>, int> known;
    auto const imageOf = [&](std::vector<Placed> const& placed) {
        if (placed.empty())
            return -1;
        auto const [found, isNew] = known.emplace(placed, int(character.images.size()));
        if (!isNew)
            return found->second;
        Image image(character.width, character.height);
        // The first one is in front of all others.
        for (auto one = placed.rbegin(); one != placed.rend(); ++one) {
            if (one->part >= parts.size())
                throw Error("the figure has fewer pictures than expected");
            auto const& part = parts[one->part];
            int const row = (part.width + 3) & ~3;
            for (int y = std::max(0, -one->y); y < std::min(part.height, image.height - one->y); ++y) {
                for (int x = std::max(0, -one->x); x < std::min(part.width, image.width - one->x); ++x) {
                    auto const point = part.points[std::size_t(part.height - 1 - y) * std::size_t(row) + std::size_t(x)];
                    if (point != clear)
                        image.At(x + one->x, y + one->y) = palette[point];
                }
            }
        }
        character.images.push_back(std::move(image));
        return found->second;
    };

    Reader motionList(data, motions.offset);
    std::size_t const motionCount = motionList.U32();
    if (motionCount > s_most)
        throw Error("the figure has too many motions");
    std::size_t total = 0;
    for (std::size_t i = 0; i < motionCount; ++i) {
        (void)motionList.Text(); // in capitals
        auto const place = ReadPlace(motionList);
        Reader reader(data.Slice(place.offset, place.size));
        Character::Motion motion;
        motion.name = reader.Text();
        reader.Skip(1);
        (void)reader.Text();
        int const frames = reader.U16();
        total += std::size_t(frames);
        if (total > s_most)
            throw Error("the figure moves for too long");
        for (int k = 0; k < frames; ++k) {
            std::vector<Placed> placed;
            for (int left = reader.U16(); left > 0; --left) {
                Placed one {};
                one.part = reader.U32();
                one.x = reader.I16();
                one.y = reader.I16();
                placed.push_back(one);
            }
            Character::Frame frame;
            frame.image = imageOf(placed);
            int const sound = reader.U16();
            frame.sound = std::size_t(sound) < character.sounds.size() ? sound : -1;
            frame.milliseconds = reader.U16() * 10;
            frame.exit = reader.I16();
            for (int left = reader.U8(); left > 0; --left) {
                int const to = reader.U16();
                frame.branches.push_back({ to, reader.U16() });
            }
            // The shapes of its mouth, for which there is nothing to say
            for (int left = reader.U8(); left > 0; --left) {
                reader.Skip(5);
                bool const hasRegion = reader.U8();
                reader.Skip(8);
                if (hasRegion)
                    reader.Skip(reader.U32());
            }
            motion.frames.push_back(std::move(frame));
        }
        character.motions.push_back(std::move(motion));
    }
    if (character.images.empty())
        throw Error("the figure has no pictures");
    return character;
}

}
