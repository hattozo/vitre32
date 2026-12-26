// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Image.h"
#include "PortableExecutable.h"
#include "ResourceWriter.h"

#include <functional>

namespace Vitre::Import {

// A copy of a library for Windows with other icons and bitmaps in it. Nothing
// else changes, as they go into a new section at the end. Throws Error.
class ResourcePatcher {
public:
    explicit ResourcePatcher(std::vector<std::uint8_t> file);

    // Give the resource `id` the look of another one. They do nothing if it does
    // not exist, and work only once for each.
    void ReplaceIcon(std::uint32_t id, PortableExecutable const& source, std::uint32_t sourceId);
    // Bitmaps for toolbars, where light gray means transparent.
    void ReplaceToolbar(std::uint32_t id, PortableExecutable const& source, std::uint32_t sourceId);
    // The same from any picture, with its transparency
    void ReplaceBitmap(std::uint32_t id, Image const&);

    // All resources of a program and those of the file with its texts (.mui), where
    // programs since Windows Vista have them, as Wine doesn't look there. For nothing
    // else at the same time.
    void AddTexts(PortableExecutable const& texts);
    // Every resource goes through `change`, which returns nothing for those that stay
    // as they are. Also for nothing else at the same time. In a file with nothing but
    // resources, the new ones take the place of the old ones.
    using Change = std::function<std::optional<std::vector<std::uint8_t>>(PortableExecutable::Resource const&)>;
    void ReplaceAll(Change const& change);

    std::vector<std::uint8_t> Finish();

private:
    void SetResources(ResourceWriter const&);
    struct Entry { // of the table that says where a resource is
        std::uint32_t type;
        std::uint32_t id;
        std::size_t at;
    };
    void Put(std::uint32_t type, std::uint32_t id, std::vector<std::uint8_t> const& data);
    void Write16(std::size_t at, std::uint32_t value);
    void Write32(std::size_t at, std::uint32_t value);

    std::vector<std::uint8_t> m_file;
    std::vector<Entry> m_entries;
    std::vector<std::uint8_t> m_section;
    std::size_t m_header { 0 };
    std::size_t m_newHeader { 0 }; // of the section
    std::uint32_t m_address { 0 }; // of the section, in memory
    char const* m_problem { nullptr }; // why no section can be added
    bool m_isLastReplaced { false }; // instead of adding a section
    std::uint32_t m_fileAlignment { 0 };
    std::uint32_t m_memoryAlignment { 0 };
};

}
