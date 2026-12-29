// SPDX-License-Identifier: BSD-2-Clause
#include "Pictures.h"

#include <LibVitreCore/ConfigFile.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace Vitre::Boot {

// Lines that say what follows, an empty one, and then the points of all pictures:
//   Vitre32 boot screen 1
//   edition 7
//   mode DP-2 1920 1080 200000
//   picture flag 200 21000
static constexpr char s_magic[] = "Vitre32 boot screen 1";
static constexpr int s_largest = 40000;
static constexpr std::size_t s_mostPoints = 32 << 20;

void Pictures::ReadModes(std::filesystem::path const& path)
{
    // [Monitor DP-2] Mode=1920x1080@200000
    std::string const start = "Monitor ";
    auto const settings = ConfigFile::Load(path).value_or(ConfigFile {});
    for (auto const& group : settings.Sections()) {
        Mode mode;
        if (group.starts_with(start) && group.find(' ', start.size()) == std::string::npos && std::sscanf(settings.Get(group, "Mode").value_or("").c_str(), "%dx%d@%d", &mode.width, &mode.height, &mode.refresh) == 3)
            modes[group.substr(start.size())] = mode;
    }
}

std::optional<Pictures> Pictures::Read(std::filesystem::path const& path)
{
    std::ifstream file(path, std::ios::binary);
    std::string line;
    if (!std::getline(file, line) || line != s_magic)
        return std::nullopt;
    Pictures result;
    std::vector<std::string> names;
    std::size_t points = 0;
    while (std::getline(file, line) && !line.empty()) {
        std::istringstream words(line);
        std::string what, name;
        words >> what >> name;
        if (what == "edition") {
            result.edition = name;
        } else if (what == "mode") {
            Mode mode;
            if (words >> mode.width >> mode.height >> mode.refresh)
                result.modes[name] = mode;
        } else if (what == "picture") {
            Picture picture;
            if (!(words >> picture.width >> picture.height) || picture.width < 1 || picture.height < 1 || picture.width > s_largest || picture.height > s_largest)
                return std::nullopt;
            points += std::size_t(picture.width) * std::size_t(picture.height);
            if (points > s_mostPoints || result.pictures.contains(name))
                return std::nullopt;
            result.pictures[name] = picture;
            names.push_back(name);
        }
    }
    for (auto const& name : names) {
        auto& picture = result.pictures[name];
        picture.pixels.resize(std::size_t(picture.width) * std::size_t(picture.height));
        auto const size = std::streamsize(picture.pixels.size() * sizeof picture.pixels[0]);
        if (!file.read(reinterpret_cast<char*>(picture.pixels.data()), size))
            return std::nullopt;
    }
    return result;
}

bool Pictures::Write(std::filesystem::path const& path) const
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << s_magic << '\n';
    if (!edition.empty())
        file << "edition " << edition << '\n';
    for (auto const& [name, mode] : modes)
        file << "mode " << name << ' ' << mode.width << ' ' << mode.height << ' ' << mode.refresh << '\n';
    for (auto const& [name, picture] : pictures)
        file << "picture " << name << ' ' << picture.width << ' ' << picture.height << '\n';
    file << '\n';
    for (auto const& [name, picture] : pictures)
        file.write(reinterpret_cast<char const*>(picture.pixels.data()), std::streamsize(picture.pixels.size() * sizeof picture.pixels[0]));
    file.close();
    return bool(file);
}

}
