// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortableExecutable.h"

#include <map>

namespace Vitre::Import {

// Makes the part of a program for Windows that has its resources.
class ResourceWriter {
public:
    using Data = std::vector<std::uint8_t>;
    using Name = PortableExecutable::Name;

    // Replaces one that is already there.
    void Add(Name const& type, Name const& name, std::uint32_t language, Data);
    // All of it, for a place in memory
    Data Finish(std::uint32_t address) const;

private:
    // As Windows wants them: names before numbers
    struct Order {
        bool operator()(Name const&, Name const&) const;
    };
    std::map<Name, std::map<Name, std::map<std::uint32_t, Data>, Order>, Order> m_types;
};

}
