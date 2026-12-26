// SPDX-License-Identifier: BSD-2-Clause
#include "OldStyle.h"

#include "Image.h"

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

// A library with nothing but resources, all of which have the types and names given.
class Library {
public:
    void Add(std::string const& type, std::string const& name, Data data) { m_types[Type(type)][name] = std::move(data); }
    Data Finish() const
    {
        // The tables first, then the names, and then what they point to
        std::size_t tables = 16 + 8 * m_types.size();
        std::size_t count = 0;
        for (auto const& [type, names] : m_types) {
            tables += 16 + 8 * names.size() + names.size() * (16 + 8);
            count += names.size();
        }
        std::size_t const entries = tables;
        std::size_t at = entries + 16 * count;
        Data tail;
        auto const text = [&](std::string const& name) {
            auto const place = std::uint32_t(at + tail.size());
            Put16(tail, std::uint32_t(name.size()));
            auto const wide = Wide(name);
            tail.insert(tail.end(), wide.begin(), wide.end());
            return place;
        };
        std::vector<std::uint32_t> typeNames;
        std::vector<std::uint32_t> names;
        for (auto const& [type, all] : m_types) {
            typeNames.push_back(IsNumber(type) ? std::uint32_t(std::stoul(type.substr(1))) : text(type) | s_isName);
            for (auto const& [name, data] : all)
                names.push_back(IsNumber(name) ? std::uint32_t(std::stoul(name.substr(1))) : text(name) | s_isName);
        }
        std::vector<std::pair<std::uint32_t, std::uint32_t>> places;
        for (auto const& [type, all] : m_types) {
            for (auto const& [name, data] : all) {
                Fill(tail, (tail.size() + 7) / 8 * 8);
                while ((at + tail.size()) % 8)
                    tail.push_back(0);
                places.emplace_back(std::uint32_t(s_address + at + tail.size()), std::uint32_t(data.size()));
                tail.insert(tail.end(), data.begin(), data.end());
            }
        }

        Data section;
        auto const directory = [&](std::size_t named, std::size_t numbered) {
            Fill(section, section.size() + 12);
            Put16(section, std::uint32_t(named));
            Put16(section, std::uint32_t(numbered));
        };
        auto const countNamed = [](auto const& all) { return std::size_t(std::count_if(all.begin(), all.end(), [](auto const& entry) { return !IsNumber(entry.first); })); };
        directory(countNamed(m_types), m_types.size() - countNamed(m_types));
        std::size_t next = 16 + 8 * m_types.size();
        std::size_t index = 0;
        for (auto const& [type, all] : m_types) {
            Put32(section, typeNames[index++]);
            Put32(section, std::uint32_t(next) | s_isName);
            next += 16 + 8 * all.size();
        }
        std::size_t language = next;
        index = 0;
        for (auto const& [type, all] : m_types) {
            directory(countNamed(all), all.size() - countNamed(all));
            for (std::size_t i = 0; i < all.size(); ++i) {
                Put32(section, names[index++]);
                Put32(section, std::uint32_t(language) | s_isName);
                language += 24;
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            directory(0, 1);
            Put32(section, 1033);
            Put32(section, std::uint32_t(entries + 16 * i));
        }
        for (auto const& [address, size] : places) {
            Put32(section, address);
            Put32(section, size);
            Put32(section, 0);
            Put32(section, 0);
        }
        section.insert(section.end(), tail.begin(), tail.end());
        return Wrap(section);
    }

private:
    static constexpr std::uint32_t s_isName = 0x80000000;
    static constexpr std::uint32_t s_address = 0x1000;

    // Names come before numbers, as those begin with a sign that no name has.
    static bool IsNumber(std::string const& name) { return name.starts_with('~'); }
    static std::string Type(std::string const& type) { return type == "BITMAP" ? "~2" : type; }

    static Data Wrap(Data const& section)
    {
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
        Put32(file, s_address + align(section.size(), 0x1000));
        Put32(file, headers);
        Fill(file, optional + 68);
        Put16(file, 2);
        Fill(file, optional + 92);
        Put32(file, 16);
        Fill(file, optional + 96 + 2 * 8);
        Put32(file, s_address);
        Put32(file, std::uint32_t(section.size()));
        Fill(file, optional + 224);
        for (char const c : { '.', 'r', 's', 'r', 'c', '\0', '\0', '\0' })
            file.push_back(std::uint8_t(c));
        Put32(file, std::uint32_t(section.size()));
        Put32(file, s_address);
        Put32(file, align(section.size(), 0x200));
        Put32(file, headers);
        Fill(file, file.size() + 12);
        Put32(file, 0x40000040); // data to read
        Fill(file, headers);
        file.insert(file.end(), section.begin(), section.end());
        Fill(file, headers + align(section.size(), 0x200));
        return file;
    }

    std::map<std::string, std::map<std::string, Data>> m_types;
};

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

    Library library;
    library.Add("PACKTHEM_VERSION", "~1", { 3, 0 });
    std::string const end(2, '\0');
    library.Add("COLORNAMES", "~1", Wide("NormalColor" + end));
    library.Add("SIZENAMES", "~1", Wide("NormalSize" + end));
    library.Add("FILERESNAMES", "~1", Wide("NORMAL_INI" + end));
    library.Add("TEXTFILE", "NORMAL_INI", Wide(text));
    for (auto const& [name, source] : pictures) {
        std::ifstream in(directory / source, std::ios::binary);
        std::vector<std::uint8_t> const data { std::istreambuf_iterator<char>(in), {} };
        if (!data.empty())
            library.Add("BITMAP", name, Bitmap(ReadPng(Bytes(data))));
    }
    return library.Finish();
}

}
