// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <optional>

namespace Vitre::Import {

// The resources of a program or library for Windows. Nothing else in it is
// looked at, and nothing is run.
class PortableExecutable {
public:
    enum Type { Cursor = 1, Bitmap = 2, Icon = 3, GroupCursor = 12, GroupIcon = 14, Html = 23 };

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

    std::vector<Resource> const& Resources() const { return m_resources; }
    // In the first language.
    std::optional<Bytes> Find(Name const& type, Name const& name) const;
    std::vector<Name> Names(Name const& type) const;

private:
    struct Section {
        std::uint32_t address;
        std::uint32_t size;
        std::uint32_t offset;
    };
    std::size_t OffsetOf(std::uint32_t address) const;

    std::vector<Section> m_sections;
    std::vector<Resource> m_resources;
};

}
