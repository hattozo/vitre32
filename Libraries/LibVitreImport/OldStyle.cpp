// SPDX-License-Identifier: BSD-2-Clause
#include "OldStyle.h"

#include "Image.h"
#include "ResourceWriter.h"

#include <LibVitreCore/ConfigFile.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

namespace Vitre::Import {

namespace {

using Data = std::vector<std::uint8_t>;
using Properties = std::map<std::string, std::string>;
// By part and state, such as ".pushbutton(hot)", or nothing for the class itself
using Class = std::map<std::string, Properties>;

void Put16(Data& data, std::uint32_t value)
{
    data.push_back(std::uint8_t(value));
    data.push_back(std::uint8_t(value >> 8));
}
void Put32(Data& data, std::uint32_t value)
{
    Put16(data, value);
    Put16(data, value >> 16);
}
void Fill(Data& data, std::size_t size) { data.resize(std::max(data.size(), size)); }

// All of it is ASCII.
Data Wide(std::string const& text)
{
    Data data;
    for (char const c : text)
        Put16(data, std::uint8_t(c) < 128 ? std::uint8_t(c) : '?');
    return data;
}

std::string Upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
    return text;
}

// The names of resources are in capitals, and Wine takes "_" for the dot.
std::string ResourceName(std::string name)
{
    std::replace_if(name.begin(), name.end(), [](char c) { return c == '.' || c == '-'; }, '_');
    return Upper(std::move(name));
}

// Wine multiplies the colors with the transparency itself, which the pictures of
// Windows Vista have done already.
Data Bitmap(Image const& image)
{
    bool const isSolid = std::all_of(image.pixels.begin(), image.pixels.end(), [](std::uint32_t pixel) { return pixel >> 24 == 255; });
    Data data;
    Put32(data, 40);
    Put32(data, std::uint32_t(image.width));
    Put32(data, std::uint32_t(image.height));
    Put16(data, 1);
    Put16(data, isSolid ? 24 : 32);
    Fill(data, 40);
    for (int y = image.height - 1; y >= 0; --y) {
        for (int x = 0; x < image.width; ++x) {
            auto const pixel = image.At(x, y);
            std::uint32_t const alpha = pixel >> 24;
            for (int shift = 0; shift < 24; shift += 8) {
                auto const color = pixel >> shift & 255;
                data.push_back(std::uint8_t(alpha ? std::min(255u, (color * 255 + alpha / 2) / alpha) : 0));
            }
            if (!isSolid)
                data.push_back(std::uint8_t(alpha));
        }
        while (data.size() % 4)
            data.push_back(0);
    }
    return data;
}

// A library with nothing but resources
Data Library(ResourceWriter const& resources)
{
    static constexpr std::uint32_t address = 0x1000;
    auto const section = resources.Finish(address);
    auto const align = [](std::size_t value, std::size_t to) { return std::uint32_t((value + to - 1) / to * to); };
    static constexpr std::uint32_t headers = 0x200;
    Data file { 'M', 'Z' };
    Fill(file, 60);
    Put32(file, 64);
    for (char const c : { 'P', 'E', '\0', '\0' })
        file.push_back(std::uint8_t(c));
    Put16(file, 0x14c); // for the 386, which any other reads, too
    Put16(file, 1);     // section
    Fill(file, file.size() + 12);
    Put16(file, 224);
    Put16(file, 0x2102); // a library
    std::size_t const optional = file.size();
    Put16(file, 0x10b);
    Fill(file, optional + 28);
    Put32(file, 0x10000000); // where it would like to be
    Put32(file, 0x1000);
    Put32(file, 0x200);
    Put16(file, 5);
    Fill(file, optional + 48);
    Put16(file, 5);
    Fill(file, optional + 56);
    Put32(file, address + align(section.size(), 0x1000));
    Put32(file, headers);
    Fill(file, optional + 68);
    Put16(file, 2);
    Fill(file, optional + 92);
    Put32(file, 16);
    Fill(file, optional + 96 + 2 * 8);
    Put32(file, address);
    Put32(file, std::uint32_t(section.size()));
    Fill(file, optional + 224);
    for (char const c : { '.', 'r', 's', 'r', 'c', '\0', '\0', '\0' })
        file.push_back(std::uint8_t(c));
    Put32(file, std::uint32_t(section.size()));
    Put32(file, address);
    Put32(file, align(section.size(), 0x200));
    Put32(file, headers);
    Fill(file, file.size() + 12);
    Put32(file, 0x40000040); // data to read
    Fill(file, headers);
    file.insert(file.end(), section.begin(), section.end());
    Fill(file, headers + align(section.size(), 0x200));
    return file;
}

bool IsPicture(std::string const& key) { return key.starts_with("imagefile") || key == "glyphimagefile"; }

// "Segoe UI, 9, Quality:ClearType" as Wine wants it: for the whole system in pixels
std::string Font(std::string const& text, bool inPixels)
{
    std::istringstream parts(text);
    std::string made;
    std::string part;
    for (int i = 0; std::getline(parts, part, ','); ++i) {
        part.erase(0, part.find_first_not_of(' '));
        if (part.starts_with("Quality"))
            continue;
        if (int const points = i == 1 ? std::atoi(part.c_str()) : 0; inPixels && points > 0)
            part = std::to_string(-std::lround(points * 96 / 72.0));
        made += (i ? ", " : "") + part;
    }
    return made;
}

}

std::vector<std::uint8_t> MakeOldStyle(std::filesystem::path const& directory)
{
    auto const file = ConfigFile::Load(directory / "Style.ini");
    if (!file)
        throw Error("could not read " + (directory / "Style.ini").string());

    std::map<std::string, Class> classes;
    for (auto const& section : file->Sections()) {
        auto const colons = section.find("::");
        auto const start = colons == std::string::npos ? 0 : colons + 2;
        auto const end = std::min(section.find_first_of(".(", start), section.size());
        auto& part = classes[section.substr(0, end)][section.substr(end)];
        for (auto const& key : file->Keys(section))
            part[key] = file->Get(section, key).value_or("");
    }
    classes.erase("format");

    // What a class takes from others, which the older format can't say
    std::string text;
    std::map<std::string, std::string> pictures; // their names there
    for (auto const& [name, own] : classes) {
        // The windows of programs have no other.
        if ((name.find("::") != std::string::npos && !name.starts_with("explorer::")) || name.starts_with("dwm"))
            continue;
        Class whole = own;
        std::string base = name;
        for (int depth = 0; depth < 10; ++depth) {
            auto const all = classes.find(base);
            if (all == classes.end())
                break;
            for (auto const& [part, properties] : all->second)
                whole[part].insert(properties.begin(), properties.end());
            auto const itself = all->second.find("");
            auto const inherits = itself == all->second.end() ? Properties::const_iterator {} : itself->second.find("inherits");
            if (itself == all->second.end() || inherits == itself->second.end())
                break;
            base = inherits->second;
        }
        bool const isSystem = name == "sysmetrics";
        for (auto const& [part, properties] : whole) {
            text += '[' + name + part + "]\r\n";
            for (auto const& [key, value] : properties) {
                if (key == "inherits" || key == "transitiondurations" || key == "atlasrect" || value.find_first_of("\r\n;") != std::string::npos)
                    continue;
                if (IsPicture(key)) {
                    if (value.empty() || value.find('/') != std::string::npos)
                        continue;
                    auto const picture = ResourceName(value);
                    pictures[picture] = value;
                    text += key + '=' + picture + "\r\n";
                } else {
                    text += key + '=' + (key.ends_with("font") ? Font(value, isSystem) : value) + "\r\n";
                }
            }
            text += "\r\n";
        }
    }

    ResourceWriter resources;
    auto const add = [&resources](char const* type, Data data) { resources.Add({ 0, type }, { 1, {} }, 1033, std::move(data)); };
    add("PACKTHEM_VERSION", { 3, 0 });
    std::string const end(2, '\0');
    add("COLORNAMES", Wide("NormalColor" + end));
    add("SIZENAMES", Wide("NormalSize" + end));
    add("FILERESNAMES", Wide("NORMAL_INI" + end));
    resources.Add({ 0, "TEXTFILE" }, { 0, "NORMAL_INI" }, 1033, Wide(text));
    for (auto const& [name, source] : pictures) {
        std::ifstream in(directory / source, std::ios::binary);
        std::vector<std::uint8_t> const data { std::istreambuf_iterator<char>(in), {} };
        if (!data.empty())
            resources.Add({ PortableExecutable::Bitmap, {} }, { 0, name }, 1033, Bitmap(ReadPng(Bytes(data))));
    }
    return Library(resources);
}

}
