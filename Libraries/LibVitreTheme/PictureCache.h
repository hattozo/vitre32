// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

// Large pictures of a visual style, unpacked. Every program with a window needs them, so they
// share one copy: a file in the cache of the user, which all of them map.
namespace Vitre::PictureCache {

struct Picture {
    int width;
    int height;
    std::shared_ptr<std::uint32_t const> pixels;
};
// Nothing if it isn't there, or not as new as the file that it was made of
std::optional<Picture> Find(std::filesystem::path const& file, bool isPremultiplied);
// False if it is too small to be worth it, or there is no place for it
bool Keep(std::filesystem::path const& file, bool isPremultiplied, int width, int height, std::vector<std::uint32_t> const& pixels);

}
