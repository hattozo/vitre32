// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <optional>
#include <utility>

namespace Vitre::Import {

// What a program or library says about itself, for its properties. Programs of
// Windows (PE) and of Unix (ELF) are understood.
struct ProgramDetails {
    enum class Format { Windows, Elf };
    enum class Kind { Window, Console, Library, Driver, Other };

    Format format { Format::Windows };
    Kind kind { Kind::Other };
    int bits { 32 };
    std::string machine; // such as "x86-64"
    std::int64_t built { 0 }; // in seconds since 1970, or zero
    std::vector<std::string> libraries; // that it needs

    // Of Windows
    std::vector<std::pair<std::string, std::string>> version; // such as "ProductName", in the file's order
    std::string fileVersion;                                  // from numbers, which are always there
    std::string productVersion;
    bool isDotNet { false };
    bool isSigned { false }; // by someone, which is not checked

    // Of Unix
    std::string system; // that it is for, such as "FreeBSD"
    std::string interpreter;
    std::string soName;
    std::string runPath;
    std::string buildId;
    bool isStatic { false };
    bool isStripped { false };
    bool hasDebugInfo { false };

    std::string Version(std::string_view key) const;
};

// Nothing for other files. Damaged ones give what could be read.
std::optional<ProgramDetails> ReadProgramDetails(Bytes);

}
