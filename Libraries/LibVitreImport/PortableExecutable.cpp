// SPDX-License-Identifier: BSD-2-Clause
#include "PortableExecutable.h"

#include <algorithm>
#include <map>

namespace Vitre::Import {

// More than any real file has. Directories may refer to one another in a loop.
static constexpr std::size_t MaxResources = 100000;

std::size_t PortableExecutable::OffsetOf(std::uint32_t address) const
{
    for (auto const& section : m_sections) {
        if (address >= section.address && address - section.address < section.size)
            return std::size_t(section.offset) + (address - section.address);
    }
    throw Error("an address lies outside of all sections");
}

PortableExecutable::PortableExecutable(Bytes file)
    : m_file(file)
{
    if (!file.StartsWith("MZ"))
        throw Error("not a program for Windows");
    std::size_t const header = file.U32(0x3c);
    if (file.U32(header) != 0x00004550)
        throw Error("not a 32 or 64-bit program for Windows");
    int const sections = file.U16(header + 6);
    std::size_t const optional = header + 24;
    std::size_t const table = optional + file.U16(header + 20);
    auto const magic = file.U16(optional);
    if (magic != 0x10b && magic != 0x20b)
        throw Error("an unknown kind of program");
    std::size_t const directories = optional + (magic == 0x20b ? 112 : 96);
    m_is64Bit = magic == 0x20b;
    m_machine = file.U16(header + 4);
    m_time = file.U32(header + 8);
    m_characteristics = file.U16(header + 22);
    m_subsystem = file.U16(optional + 68);
    for (std::size_t i = 0; i < std::min(file.U32(directories - 4), 16u); ++i)
        m_directories.push_back(file.U32(directories + 8 * i));

    for (int i = 0; i < sections; ++i) {
        std::size_t const at = table + 40 * std::size_t(i);
        m_sections.push_back({ file.U32(at + 12), std::max(file.U32(at + 8), file.U32(at + 16)), file.U32(at + 20) });
    }

    auto const address = AddressOf(Directory::Resources);
    if (!address)
        return;
    auto const root = file.From(OffsetOf(address));
    struct Entry {
        Name name;
        std::uint32_t target;
        bool isDirectory;
    };
    std::size_t visited = 0;
    auto const list = [&](std::size_t at) {
        std::vector<Entry> entries;
        std::size_t const count = std::size_t(root.U16(at + 12)) + root.U16(at + 14);
        for (std::size_t i = 0; i < count; ++i) {
            if (++visited > MaxResources)
                throw Error("too many resources");
            auto const id = root.U32(at + 16 + 8 * i);
            auto const target = root.U32(at + 20 + 8 * i);
            Name name { id, {} };
            if (id >> 31) {
                std::size_t const text = id & 0x7fffffff;
                name = { 0, FromUtf16(root, text + 2, root.U16(text)) };
            }
            entries.push_back({ std::move(name), target & 0x7fffffff, bool(target >> 31) });
        }
        return entries;
    };

    for (auto const& type : list(0)) {
        if (!type.isDirectory)
            continue;
        for (auto const& name : list(type.target)) {
            if (!name.isDirectory)
                continue;
            for (auto const& language : list(name.target)) {
                if (language.isDirectory)
                    continue;
                // One broken resource is no reason to lose the others.
                try {
                    auto const data = file.Slice(OffsetOf(root.U32(language.target)), root.U32(language.target + 4));
                    m_resources.push_back({ type.name, name.name, language.name.id, data });
                } catch (Error const&) {
                }
            }
        }
    }
}

std::uint32_t PortableExecutable::AddressOf(Directory directory) const
{
    auto const index = std::size_t(directory);
    return index < m_directories.size() ? m_directories[index] : 0;
}

std::uint32_t PortableExecutable::Language() const
{
    std::map<std::uint32_t, int> counts;
    for (auto const& resource : m_resources) {
        if (resource.type.text.empty() && resource.type.id == String && resource.language)
            ++counts[resource.language];
    }
    auto const most = std::ranges::max_element(counts, {}, [](auto const& entry) { return entry.second; });
    return most == counts.end() ? 0 : most->first;
}

std::string PortableExecutable::Text(std::uint32_t id) const
{
    // They are in blocks of 16, each with its length.
    auto const block = Find({ String, {} }, { id / 16 + 1, {} });
    if (!block)
        return {};
    std::size_t at = 0;
    for (std::uint32_t i = 0; i < id % 16; ++i)
        at += 2 + 2 * std::size_t(block->U16(at));
    return FromUtf16(*block, at + 2, block->U16(at));
}

std::optional<Bytes> PortableExecutable::Find(Name const& type, Name const& name) const
{
    for (auto const& resource : m_resources) {
        if (resource.type == type && resource.name == name)
            return resource.data;
    }
    return {};
}

std::vector<PortableExecutable::Name> PortableExecutable::Names(Name const& type) const
{
    std::vector<Name> names;
    for (auto const& resource : m_resources) {
        if (resource.type == type && (names.empty() || names.back() != resource.name))
            names.push_back(resource.name);
    }
    return names;
}

}
