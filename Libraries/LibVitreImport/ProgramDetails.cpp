// SPDX-License-Identifier: BSD-2-Clause
#include "ProgramDetails.h"

#include "PortableExecutable.h"

#include <algorithm>
#include <cstdio>

namespace Vitre::Import {

static constexpr std::size_t s_maximumEntries = 4096; // of any table

std::string ProgramDetails::Version(std::string_view key) const
{
    for (auto const& [name, value] : version) {
        if (name == key)
            return value;
    }
    return {};
}

static std::string TextAt(Bytes const& data, std::size_t offset)
{
    std::string text;
    while (offset < data.Size() && data.Data()[offset] && text.size() < 4096)
        text.push_back(char(data.Data()[offset++]));
    return text;
}

static std::string Dotted(std::uint32_t high, std::uint32_t low)
{
    return std::to_string(high >> 16) + '.' + std::to_string(high & 0xffff) + '.' + std::to_string(low >> 16) + '.' + std::to_string(low & 0xffff);
}

// A tree of names and values: VS_VERSIONINFO, StringFileInfo, one table for
// each language, and its strings.
static void ReadVersion(Bytes const& data, std::size_t at, std::size_t end, int depth, ProgramDetails& details)
{
    auto const aligned = [](std::size_t offset) { return (offset + 3) & ~std::size_t(3); };
    std::size_t entries = 0;
    while (at + 6 <= end && ++entries < s_maximumEntries) {
        std::size_t const length = data.U16(at);
        if (length < 6)
            return;
        std::size_t const last = std::min(at + length, end);
        std::size_t const valueLength = std::size_t(data.U16(at + 2)) * (data.U16(at + 4) == 1 ? 2 : 1);
        std::string const key = FromUtf16(data, at + 6, (last - at - 6) / 2);
        std::size_t text = at + 6;
        while (text + 2 <= last && data.U16(text))
            text += 2;
        std::size_t const value = aligned(text + 2);
        if (depth == 0) {
            if (value + 24 <= last && data.U32(value) == 0xfeef04bd) {
                details.fileVersion = Dotted(data.U32(value + 8), data.U32(value + 12));
                details.productVersion = Dotted(data.U32(value + 16), data.U32(value + 20));
            }
            ReadVersion(data, aligned(value + valueLength), last, 1, details);
        } else if (depth == 3) {
            if (auto content = value < last ? FromUtf16(data, value, (last - value) / 2) : ""; !content.empty())
                details.version.emplace_back(key, std::move(content));
        } else if (key == "StringFileInfo" || (depth == 2 && details.version.empty())) {
            ReadVersion(data, value, last, depth + 1, details); // only the first language
        }
        at = aligned(at + length);
    }
}

static std::string WindowsMachine(std::uint16_t number)
{
    switch (number) {
    case 0x14c:
        return "x86";
    case 0x8664:
        return "x86-64";
    case 0x1c0:
    case 0x1c4:
        return "ARM";
    case 0xaa64:
        return "ARM64";
    case 0x200:
        return "Itanium";
    case 0x184:
        return "Alpha";
    case 0x166:
        return "MIPS";
    case 0x1f0:
        return "PowerPC";
    default:
        return {};
    }
}

static ProgramDetails ReadWindows(Bytes file)
{
    PortableExecutable const program(file);
    ProgramDetails details;
    details.bits = program.Is64Bit() ? 64 : 32;
    details.machine = WindowsMachine(program.Machine());
    // Many linkers write a hash there instead, to always make the same file.
    static constexpr std::uint32_t year1990 = 631152000;
    static constexpr std::uint32_t year2050 = 2524608000;
    if (program.Time() > year1990 && program.Time() < year2050)
        details.built = program.Time();
    using Kind = ProgramDetails::Kind;
    auto const subsystem = program.Subsystem();
    details.kind = program.Characteristics() & 0x2000 ? Kind::Library
        : subsystem == 2                              ? Kind::Window
        : subsystem == 3                              ? Kind::Console
        : subsystem == 1                              ? Kind::Driver
                                                      : Kind::Other;
    using Directory = PortableExecutable::Directory;
    details.isDotNet = program.AddressOf(Directory::DotNet);
    details.isSigned = program.AddressOf(Directory::Certificates);
    try {
        if (auto const imports = program.AddressOf(Directory::Imports)) {
            auto const table = file.From(program.OffsetOf(imports));
            for (std::size_t i = 0; i < s_maximumEntries && table.U32(20 * i + 12); ++i)
                details.libraries.push_back(TextAt(file, program.OffsetOf(table.U32(20 * i + 12))));
        }
    } catch (Error const&) {
    }
    for (auto const& resource : program.Resources()) {
        if (resource.type != PortableExecutable::Name { PortableExecutable::Version, {} })
            continue;
        try {
            ReadVersion(resource.data, 0, resource.data.Size(), 0, details);
        } catch (Error const&) {
        }
        break;
    }
    return details;
}

static std::string ElfMachine(std::uint32_t number, int bits, bool littleEndian)
{
    switch (number) {
    case 2:
    case 18:
        return "SPARC";
    case 43:
        return "SPARC64";
    case 3:
        return "x86";
    case 8:
        return "MIPS";
    case 20:
        return "PowerPC";
    case 21:
        return littleEndian ? "PowerPC64 (little-endian)" : "PowerPC64";
    case 22:
        return "S/390";
    case 40:
        return "ARM";
    case 62:
        return "x86-64";
    case 183:
        return "ARM64";
    case 243:
        return bits == 64 ? "RISC-V 64" : "RISC-V 32";
    case 258:
        return "LoongArch";
    default:
        return {};
    }
}

static ProgramDetails ReadElf(Bytes file)
{
    ProgramDetails details;
    details.format = ProgramDetails::Format::Elf;
    bool const wide = file.U8(4) == 2;
    bool const little = file.U8(5) != 2;
    details.bits = wide ? 64 : 32;
    auto const number = [&](std::size_t offset, int size) {
        std::uint64_t value = 0;
        for (int i = 0; i < size; ++i)
            value |= std::uint64_t(file.U8(offset + std::size_t(i))) << 8 * (little ? i : size - 1 - i);
        return value;
    };
    auto const word = [&](std::size_t offset) { return number(offset, wide ? 8 : 4); };
    int const type = int(number(16, 2));
    details.machine = ElfMachine(std::uint32_t(number(18, 2)), details.bits, little);
    switch (file.U8(7)) {
    case 2:
        details.system = "NetBSD";
        break;
    case 6:
        details.system = "Solaris";
        break;
    case 9:
        details.system = "FreeBSD";
        break;
    case 12:
        details.system = "OpenBSD";
        break;
    default:
        break; // most leave it empty
    }

    struct Segment {
        std::uint64_t type;
        std::uint64_t offset;
        std::uint64_t address;
        std::uint64_t size;
    };
    std::vector<Segment> segments;
    bool isPositionIndependentProgram = false;
    try {
        std::size_t const table = word(wide ? 32 : 28);
        std::size_t const entry = number(wide ? 54 : 42, 2);
        std::size_t const count = number(wide ? 56 : 44, 2);
        for (std::size_t i = 0; i < std::min(count, s_maximumEntries); ++i) {
            std::size_t const at = table + i * entry;
            segments.push_back({ number(at, 4), word(at + (wide ? 8 : 4)), word(at + (wide ? 16 : 8)), word(at + (wide ? 32 : 16)) });
        }
        auto const offsetOf = [&](std::uint64_t address) -> std::size_t {
            for (auto const& segment : segments) {
                if (segment.type == 1 && address >= segment.address && address - segment.address < segment.size)
                    return std::size_t(segment.offset + (address - segment.address));
            }
            throw Error("an address lies outside of all segments");
        };
        details.isStatic = true;
        for (auto const& segment : segments) {
            if (segment.type == 3)
                details.interpreter = TextAt(file, std::size_t(segment.offset));
            if (segment.type == 4) {
                // Notes: the build's identification, or the system's name.
                std::size_t at = std::size_t(segment.offset);
                std::size_t const end = at + std::size_t(std::min<std::uint64_t>(segment.size, 65536));
                while (at + 12 <= end) {
                    std::size_t const nameSize = number(at, 4);
                    std::size_t const size = number(at + 4, 4);
                    auto const note = number(at + 8, 4);
                    auto const name = TextAt(file.Slice(at + 12, nameSize), 0);
                    std::size_t const data = at + 12 + ((nameSize + 3) & ~std::size_t(3));
                    if (name == "GNU" && note == 3 && size <= 64) {
                        for (std::size_t i = 0; i < size; ++i) {
                            char text[3];
                            std::snprintf(text, sizeof text, "%02x", file.U8(data + i));
                            details.buildId += text;
                        }
                    } else if (details.system.empty() && note == 1) {
                        details.system = name == "GNU" ? (size >= 4 && number(data, 4) == 0 ? "Linux" : "") : name == "FreeBSD" || name == "OpenBSD" || name == "NetBSD" ? name : "";
                    }
                    at = data + ((size + 3) & ~std::size_t(3));
                }
            }
            if (segment.type != 2)
                continue;
            details.isStatic = false;
            std::size_t strings = 0;
            std::vector<std::pair<std::uint64_t, std::uint64_t>> texts;
            std::size_t const size = wide ? 16 : 8;
            for (std::size_t i = 0; i < s_maximumEntries && i * size < segment.size; ++i) {
                auto const tag = word(std::size_t(segment.offset) + i * size);
                auto const value = word(std::size_t(segment.offset) + i * size + size / 2);
                if (tag == 0)
                    break;
                if (tag == 5)
                    strings = offsetOf(value);
                else if (tag == 1 || tag == 14 || tag == 15 || tag == 29)
                    texts.emplace_back(tag, value);
                else if (tag == 0x6ffffffb)
                    isPositionIndependentProgram = value & 0x08000000;
            }
            for (auto const& [tag, value] : texts) {
                auto const text = TextAt(file, strings + std::size_t(value));
                if (tag == 1)
                    details.libraries.push_back(text);
                else
                    (tag == 14 ? details.soName : details.runPath) = text;
            }
        }
    } catch (Error const&) {
    }

    using Kind = ProgramDetails::Kind;
    bool const isProgram = type == 2 || (type == 3 && (isPositionIndependentProgram || (!details.interpreter.empty() && details.soName.empty())));
    details.kind = isProgram ? Kind::Console : type == 3 ? Kind::Library : Kind::Other;
    if (type != 3 && type != 2)
        details.isStatic = false;
    // It does not say whether it opens windows, but the libraries give a hint.
    static constexpr std::string_view windowed[] = { "libX11.", "libxcb.", "libwayland-client.", "libgtk-", "libgdk-", "libgdk_", "libQt", "libSDL", "libGL.", "libEGL.", "libvulkan.", "libglfw.", "libwx_", "libfltk", "libKF" };
    if (isProgram && std::any_of(details.libraries.begin(), details.libraries.end(), [](auto const& library) {
            return std::any_of(std::begin(windowed), std::end(windowed), [&](auto name) { return library.starts_with(name); });
        }))
        details.kind = Kind::Window;

    details.isStripped = true;
    try {
        std::size_t const table = word(wide ? 40 : 32);
        std::size_t const entry = number(wide ? 58 : 46, 2);
        std::size_t const count = number(wide ? 60 : 48, 2);
        std::size_t const names = std::size_t(word(table + number(wide ? 62 : 50, 2) * entry + (wide ? 24 : 16)));
        for (std::size_t i = 0; i < count && table; ++i) {
            std::size_t const at = table + i * entry;
            details.isStripped = details.isStripped && number(at + 4, 4) != 2;
            details.hasDebugInfo = details.hasDebugInfo || TextAt(file, names + number(at, 4)) == ".debug_info";
        }
    } catch (Error const&) {
    }
    return details;
}

std::optional<ProgramDetails> ReadProgramDetails(Bytes file)
{
    try {
        if (file.StartsWith("MZ"))
            return ReadWindows(file);
        if (file.StartsWith("\x7f"
                            "ELF"))
            return ReadElf(file);
    } catch (Error const&) {
    }
    return {};
}

}
