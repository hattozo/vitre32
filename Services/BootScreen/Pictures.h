// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Vitre::Boot {

struct Picture {
    int width { 0 };
    int height { 0 };
    std::vector<std::uint32_t> pixels; // 0x00RRGGBB
    std::uint32_t At(int x, int y) const { return pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
};

// How a monitor is used in the session. The boot screen begins with the same, as some
// stay black for seconds after each change.
struct Mode {
    int width { 0 };
    int height { 0 };
    int refresh { 0 }; // mHz
};

// All that the boot screen shows, in one file, as nothing else can be read that early.
// MakeBootScreen writes it.
struct Pictures {
    std::string edition; // "2000", "XP", "Vista", "7", or nothing without an import
    std::map<std::string, Picture> pictures;
    std::map<std::string, Mode> modes; // by the name of the connector

    Picture const* Find(char const* name) const
    {
        auto const it = pictures.find(name);
        return it == pictures.end() ? nullptr : &it->second;
    }

    // Those of the session, from its settings
    void ReadModes(std::filesystem::path const& settings);

    static std::optional<Pictures> Read(std::filesystem::path const&);
    bool Write(std::filesystem::path const&) const;
};

}
