// SPDX-License-Identifier: BSD-2-Clause
#include "ResourcePatcher.h"

#include "Image.h"

#include <algorithm>
#include <map>

namespace Vitre::Import {

using PE = PortableExecutable;

static std::uint32_t Align(std::size_t value, std::uint32_t alignment) { return std::uint32_t((value + alignment - 1) / alignment * alignment); }

ResourcePatcher::ResourcePatcher(std::vector<std::uint8_t> data)
    : m_file(std::move(data))
{
    Bytes const file(m_file);
    PE const program(file); // checks the rest
    m_header = file.U32(0x3c);
    std::size_t const optional = m_header + 24;
    m_memoryAlignment = file.U32(optional + 32);
    m_fileAlignment = file.U32(optional + 36);
    auto const isGood = [](std::uint32_t alignment) { return alignment >= 512 && alignment <= 65536 && (alignment & (alignment - 1)) == 0; };
    if (!isGood(m_memoryAlignment) || !isGood(m_fileAlignment))
        throw Error("an unusual alignment");
    int const sections = file.U16(m_header + 6);
    m_newHeader = optional + file.U16(m_header + 20) + 40 * std::size_t(sections);
    if (m_newHeader + 40 > file.U32(optional + 60))
        m_problem = "there is no room for another section";
    // What older programs have there only makes them start faster, with the very
    // libraries that they were made with ("bound imports").
    std::size_t const bound = optional + (program.Is64Bit() ? 112 : 96) + 8 * 11;
    if (bound + 8 <= optional + file.U16(m_header + 20) && file.U32(bound) >= m_newHeader && file.U32(bound) < m_newHeader + 40 && file.U32(bound + 4) <= file.U32(optional + 60) - file.U32(bound)) {
        std::fill_n(m_file.begin() + file.U32(bound), file.U32(bound + 4), std::uint8_t(0));
        std::fill_n(m_file.begin() + std::ptrdiff_t(bound), 8, std::uint8_t(0));
    }
    for (std::size_t i = 0; i < 40 && !m_problem; ++i) {
        if (file.U8(m_newHeader + i))
            m_problem = "something lies behind the sections";
    }
    std::uint32_t end = file.U32(optional + 56);
    for (int i = 0; i < sections; ++i) {
        auto const at = m_newHeader - 40 * std::size_t(sections - i);
        end = std::max(end, file.U32(at + 12) + std::max(file.U32(at + 8), file.U32(at + 16)));
    }
    if (end > 1u << 30)
        throw Error("too large");
    m_address = Align(end, m_memoryAlignment);

    auto const address = program.AddressOf(PE::Directory::Resources);
    if (!address)
        throw Error("there are no resources");
    auto const base = program.OffsetOf(address);
    auto const root = file.From(base);
    std::size_t visited = 0;
    auto const list = [&](std::uint32_t at) {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> found;
        std::size_t const count = std::size_t(root.U16(at + 12)) + root.U16(at + 14);
        for (std::size_t i = 0; i < count; ++i) {
            if (++visited > 100000)
                throw Error("too many resources");
            found.emplace_back(root.U32(at + 16 + 8 * i), root.U32(at + 20 + 8 * i));
        }
        return found;
    };
    static constexpr std::uint32_t directory = 0x80000000;
    for (auto const& [type, names] : list(0)) {
        if ((type != PE::Icon && type != PE::GroupIcon && type != PE::Bitmap) || !(names & directory))
            continue;
        for (auto const& [id, languages] : list(names & ~directory)) {
            if ((id & directory) || !(languages & directory))
                continue;
            for (auto const& [language, target] : list(languages & ~directory)) {
                if (target & directory)
                    continue;
                root.Slice(target, 16);
                m_entries.push_back({ type, id, base + target });
            }
        }
    }
}

void ResourcePatcher::Write16(std::size_t at, std::uint32_t value)
{
    m_file.at(at) = std::uint8_t(value);
    m_file.at(at + 1) = std::uint8_t(value >> 8);
}

void ResourcePatcher::Write32(std::size_t at, std::uint32_t value)
{
    Write16(at, value & 0xffff);
    Write16(at + 2, value >> 16);
}

void ResourcePatcher::Put(std::uint32_t type, std::uint32_t id, std::vector<std::uint8_t> const& data)
{
    m_section.resize(Align(m_section.size(), 8));
    auto const address = m_address + std::uint32_t(m_section.size());
    m_section.insert(m_section.end(), data.begin(), data.end());
    for (auto const& entry : m_entries) {
        if (entry.type != type || entry.id != id)
            continue;
        Write32(entry.at, address);
        Write32(entry.at + 4, std::uint32_t(data.size()));
    }
}

void ResourcePatcher::ReplaceIcon(std::uint32_t id, PE const& source, std::uint32_t sourceId)
{
    // Its pictures have numbers of their own, which can be used again.
    std::vector<std::uint32_t> ids;
    std::vector<int> sizes;
    {
        Bytes const file(m_file);
        PE const now(file);
        for (auto const& entry : m_entries) {
            if (entry.type != PE::GroupIcon || entry.id != id)
                continue;
            auto const data = file.From(now.OffsetOf(file.U32(entry.at)));
            for (std::size_t i = 0; i < data.U16(4); ++i) {
                ids.push_back(data.U16(6 + 14 * i + 12));
                sizes.push_back(data.U8(6 + 14 * i) ? data.U8(6 + 14 * i) : 256);
            }
            break;
        }
    }
    auto const group = source.Find({ PE::GroupIcon, {} }, { sourceId, {} });
    if (ids.empty() || !group)
        return;
    // The best of each size, the largest first
    struct Picture {
        std::size_t at;
        int depth;
    };
    std::map<int, Picture, std::greater<>> best;
    for (std::size_t i = 0; i < group->U16(4); ++i) {
        std::size_t const at = 6 + 14 * i;
        int const width = group->U8(at) ? group->U8(at) : 256;
        int const depth = group->U16(at + 6);
        if (auto const it = best.find(width); it == best.end() || it->second.depth < depth)
            best[width] = { at, depth };
    }
    // Without room for all, those sizes are left out that it did not have before.
    for (auto it = best.end(); it != best.begin() && best.size() > ids.size();) {
        --it;
        if (std::find(sizes.begin(), sizes.end(), it->first) == sizes.end())
            it = best.erase(it);
    }
    std::vector<std::uint8_t> header { 0, 0, 1, 0, 0, 0 };
    std::size_t count = 0;
    for (auto const& [width, picture] : best) {
        auto const image = source.Find({ PE::Icon, {} }, { group->U16(picture.at + 12), {} });
        if (!image || count == ids.size())
            continue;
        Put(PE::Icon, ids[count], { image->Data(), image->Data() + image->Size() });
        for (std::size_t i = 0; i < 12; ++i)
            header.push_back(group->U8(picture.at + i));
        header.push_back(std::uint8_t(ids[count]));
        header.push_back(std::uint8_t(ids[count] >> 8));
        ++count;
    }
    if (count == 0)
        return;
    header[4] = std::uint8_t(count);
    Put(PE::GroupIcon, id, header);
}

void ResourcePatcher::ReplaceToolbar(std::uint32_t id, PE const& source, std::uint32_t sourceId)
{
    auto const bitmap = source.Find({ PE::Bitmap, {} }, { sourceId, {} });
    if (!bitmap)
        return;
    auto image = ReadDib(*bitmap);
    for (auto& pixel : image.pixels)
        pixel = (pixel & 0xffffff) == 0xc0c0c0 ? 0 : 0xff000000 | pixel;
    ReplaceBitmap(id, image);
}

void ResourcePatcher::ReplaceBitmap(std::uint32_t id, Image const& image)
{
    std::vector<std::uint8_t> data;
    auto const u32 = [&](std::uint32_t value) {
        for (int i = 0; i < 4; ++i)
            data.push_back(std::uint8_t(value >> 8 * i));
    };
    for (std::uint32_t const value : { 40u, std::uint32_t(image.width), std::uint32_t(image.height), 1u | 32u << 16, 0u, std::uint32_t(image.width * image.height * 4), 0u, 0u, 0u, 0u })
        u32(value);
    for (int y = image.height - 1; y >= 0; --y) {
        for (int x = 0; x < image.width; ++x)
            u32(image.At(x, y));
    }
    Put(PE::Bitmap, id, data);
}

// Each text ends with a zero, which it doesn't need to, but some of Wine relies on it.
static std::vector<std::uint8_t> WithZeros(Bytes strings)
{
    std::vector<std::uint8_t> result;
    std::size_t at = 0;
    for (int i = 0; i < 16; ++i) {
        std::size_t const length = strings.U16(at);
        auto const text = strings.Slice(at + 2, 2 * length);
        std::size_t const more = length > 0 && length < 0xffff ? length + 1 : length;
        result.push_back(std::uint8_t(more));
        result.push_back(std::uint8_t(more >> 8));
        result.insert(result.end(), text.Data(), text.Data() + text.Size());
        result.resize(result.size() + 2 * (more - length));
        at += 2 + 2 * length;
    }
    return result;
}

void ResourcePatcher::AddTexts(PE const& texts)
{
    ResourceWriter writer;
    Bytes const file(m_file);
    PE const program(file);
    for (auto const* source : { &program, &texts }) {
        for (auto const& resource : source->Resources()) {
            // What says where the texts are, and the version, of which the program has one
            if (resource.type.text == "MUI" || (source == &texts && resource.type.id == PE::Version))
                continue;
            writer.Add(resource.type, resource.name, resource.language,
                resource.type == PE::Name { PE::String, {} } ? WithZeros(resource.data) : std::vector<std::uint8_t>(resource.data.Data(), resource.data.Data() + resource.data.Size()));
        }
    }
    SetResources(writer);
}

void ResourcePatcher::ReplaceAll(Change const& change)
{
    ResourceWriter writer;
    Bytes const file(m_file);
    PE const program(file);
    for (auto const& resource : program.Resources()) {
        auto data = change(resource);
        writer.Add(resource.type, resource.name, resource.language, data ? std::move(*data) : std::vector<std::uint8_t>(resource.data.Data(), resource.data.Data() + resource.data.Size()));
    }
    // The only section of all
    if (file.U16(m_header + 6) == 1) {
        m_newHeader -= 40;
        auto const address = file.U32(m_newHeader + 12);
        auto const offset = file.U32(m_newHeader + 20);
        if (program.AddressOf(PE::Directory::Resources) != address || offset < m_newHeader + 40 || offset > m_file.size())
            throw Error("something lies before the resources");
        m_address = address;
        m_isLastReplaced = true;
    }
    SetResources(writer);
}

void ResourcePatcher::SetResources(ResourceWriter const& writer)
{
    m_section = writer.Finish(m_address);
    PE const program((Bytes(m_file)));
    std::size_t const directory = m_header + 24 + (program.Is64Bit() ? 112 : 96) + 8 * std::size_t(PE::Directory::Resources);
    Write32(directory, m_address);
    Write32(directory + 4, std::uint32_t(m_section.size()));
}

std::vector<std::uint8_t> ResourcePatcher::Finish()
{
    if (m_section.empty())
        return m_file;
    if (m_problem && !m_isLastReplaced)
        throw Error(m_problem);
    if (m_isLastReplaced)
        m_file.resize(Bytes(m_file).U32(m_newHeader + 20));
    auto const offset = m_isLastReplaced ? std::uint32_t(m_file.size()) : Align(m_file.size(), std::max(m_fileAlignment, m_memoryAlignment)); // some map it as it is
    auto const size = std::uint32_t(m_section.size());
    m_file.resize(offset);
    m_file.insert(m_file.end(), m_section.begin(), m_section.end());
    m_file.resize(Align(m_file.size(), m_fileAlignment));
    static constexpr char name[8] = { '.', 'v', 'i', 't', 'r', 'e' };
    std::copy(std::begin(name), std::end(name), m_file.begin() + std::ptrdiff_t(m_newHeader));
    Write32(m_newHeader + 8, size);
    Write32(m_newHeader + 12, m_address);
    Write32(m_newHeader + 16, Align(size, m_fileAlignment));
    Write32(m_newHeader + 20, offset);
    Write32(m_newHeader + 36, 0x40000040); // data to read
    if (!m_isLastReplaced)
        Write16(m_header + 6, std::uint32_t(m_file[m_header + 6] | m_file[m_header + 7] << 8) + 1);
    Write32(m_header + 24 + 56, Align(m_address + size, m_memoryAlignment)); // of all
    Write32(m_header + 24 + 64, 0);                                          // the checksum, which nobody checks
    return std::move(m_file);
}

}
