// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <optional>

namespace Vitre::Import {

// A program or library for Windows: its headers and resources. Nothing in it is
// run.
class PortableExecutable {
public:
    enum Type { Cursor = 1, Bitmap = 2, Icon = 3, String = 6, GroupCursor = 12, GroupIcon = 14, Version = 16, Html = 23 };

    struct Name {
        std::uint32_t id { 0 };
        std::string text; // if not empty, used instead of the number
        bool operator==(Name const&) const = default;
    };
    struct Resource {
        Name type;
        Name name;
        std::uint32_t language { 0 };
        Bytes data;
    };

    // The data must outlive it. Throws Error.
    explicit PortableExecutable(Bytes);

    Bytes File() const { return m_file; }
    std::vector<Resource> const& Resources() const { return m_resources; }
    // In the first language.
    std::optional<Bytes> Find(Name const& type, Name const& name) const;
    std::vector<Name> Names(Name const& type) const;
    // The language of most of its texts, as a number of Windows. Zero if it has none.
    std::uint32_t Language() const;
    // A text of its string table. Empty if there is none.
    std::string Text(std::uint32_t id) const;

    enum class Directory { Exports, Imports, Resources, Exceptions, Certificates, DotNet = 14 };
    // Where it is in memory, or in the file for the certificates. Zero if there
    // is none.
    std::uint32_t AddressOf(Directory) const;
    // In the file, for an address in memory. Throws Error.
    std::size_t OffsetOf(std::uint32_t address) const;
    bool Is64Bit() const { return m_is64Bit; }
    std::uint16_t Machine() const { return m_machine; }
    std::uint16_t Characteristics() const { return m_characteristics; }
    std::uint16_t Subsystem() const { return m_subsystem; }
    std::uint32_t Time() const { return m_time; } // in seconds since 1970, but not reliable

private:
    struct Section {
        std::uint32_t address;
        std::uint32_t size;
        std::uint32_t offset;
    };

    Bytes m_file;
    bool m_is64Bit { false };
    std::uint16_t m_machine { 0 };
    std::uint16_t m_characteristics { 0 };
    std::uint16_t m_subsystem { 0 };
    std::uint32_t m_time { 0 };
    std::vector<std::uint32_t> m_directories;
    std::vector<Section> m_sections;
    std::vector<Resource> m_resources;
};

}
