// SPDX-License-Identifier: BSD-2-Clause
#include "BinaryStyle.h"

#include "Image.h"
#include "SetupInf.h"

#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <array>
#include <map>
#include <sstream>

namespace Vitre::Import {

namespace {

using PE = PortableExecutable;

// The real ones have about 4000.
constexpr std::size_t MaxRecords = 50000;

// The numbers in the file, as words
class Names {
public:
    Names()
    {
        auto const path = XdgPaths::FindResource("Import/StyleNames.ini");
        auto const file = path ? ConfigFile::Load(*path) : std::nullopt;
        if (!file)
            throw Error("the table Import/StyleNames.ini is missing. Is Vitre32 installed correctly?");
        for (auto const& section : file->Sections()) {
            for (auto const& key : file->Keys(section)) {
                std::istringstream words(file->Get(section, key).value_or(""));
                auto& list = m_words[section + "." + key];
                for (std::string word; words >> word;)
                    list.push_back(word);
            }
        }
    }

    // Some numbers are others since Windows 7, which has a class for its new taskbar.
    void UseThoseOf(std::vector<std::string> const& classes) { m_isSeven = std::find(classes.begin(), classes.end(), "taskband2") != classes.end(); }

    std::string Property(std::int32_t id) const { return Word("properties." + std::to_string(id), 0, "property" + std::to_string(id)); }
    std::string Choice(std::string const& property, std::int32_t value) const { return Word("choices." + property, value, std::to_string(value)); }

    // "taskband::toolbar.button(hot)". What has no name keeps its number.
    std::string Section(std::string const& className, std::int32_t part, std::int32_t state) const
    {
        // The parts are those of the class behind the colons, or of the one that
        // the common controls have for their fonts, such as "buttonstyle".
        auto const colons = className.rfind("::");
        auto base = colons == std::string::npos ? className : className.substr(colons + 2);
        if (base != "textstyle" && base.ends_with("style"))
            base.resize(base.size() - 5);
        if ((base == "dwmwindow" || base == "commandmodule") && m_isSeven)
            base += '7';
        auto const key = base + "." + std::to_string(part);
        auto name = className;
        if (part != 0)
            name += "." + Word(key, 0, std::to_string(part));
        if (state != 0)
            name += "(" + Word(key, state, std::to_string(state)) + ")";
        return name;
    }

private:
    std::string Word(std::string const& key, std::int32_t index, std::string fallback) const
    {
        auto const found = m_words.find(key);
        return found == m_words.end() || index < 0 || std::size_t(index) >= found->second.size() ? std::move(fallback) : found->second[std::size_t(index)];
    }

    std::map<std::string, std::vector<std::string>> m_words;
    bool m_isSeven { false };
};

// For an INI file, where nothing may start a new line or end a section
std::string Plain(std::string text)
{
    for (auto& c : text)
        c = std::uint8_t(c) < 32 || c == '[' || c == ']' || c == '=' ? '-' : c;
    return text.substr(0, 1000);
}

std::vector<std::string> ReadClasses(Bytes data)
{
    // With zeros at the end of each, as many as it needs for the next to be at a
    // multiple of eight
    std::vector<std::string> classes;
    for (std::size_t at = 0; at + 2 <= data.Size();) {
        std::size_t end = at;
        while (end + 2 <= data.Size() && data.U16(end) != 0)
            end += 2;
        if (end > at) {
            if (classes.size() == 5000 || end - at > 400)
                throw Error("this visual style has impossible names");
            classes.push_back(Plain(ToLower(FromUtf16(data, at, (end - at) / 2))));
        }
        at = end + 2;
    }
    return classes;
}

class Converter {
public:
    Converter(PE const& program, PE const* texts, std::filesystem::path const& directory)
        : m_program(program)
        , m_texts(texts)
        , m_directory(directory)
    {
    }

    std::string Value(std::string const& property, std::int32_t type, std::int32_t reference, Bytes data)
    {
        auto const numbers = [&](std::size_t count) {
            std::string text;
            for (std::size_t i = 0; i < count; ++i)
                text += (i ? ", " : "") + std::to_string(data.I32(4 * i));
            return text;
        };
        switch (type) {
        case 200:
            return m_names.Choice(property, data.I32(0));
        case 201:
            return Plain(FromUtf16(data, 0, data.Size() / 2));
        case 202: // a number
        case 207: // a size
            return numbers(1);
        case 203:
            return data.U32(0) ? "true" : "false";
        case 204:
            return std::to_string(data.U8(0)) + " " + std::to_string(data.U8(1)) + " " + std::to_string(data.U8(2));
        case 205: // left, right, top, bottom
        case 209: // left, top, right, bottom
            return numbers(4);
        case 206:
            return Picture("IMAGE", "image", reference);
        case 208:
            return numbers(2);
        case 210: {
            auto const id = std::uint32_t(reference);
            auto const text = m_texts ? m_texts->Text(id) : "";
            return Plain(text.empty() ? m_program.Text(id) : text);
        }
        case 211: // The times for fading between states: how many states there are,
                  // then a line for each with the milliseconds to all of them.
            return numbers(std::min<std::size_t>(data.Size() / 4, 1000));
        case 213:
            return Picture("STREAM", "stream", reference);
        default:
            return {};
        }
    }

private:
    std::string Picture(char const* type, char const* prefix, std::int32_t id)
    {
        auto const file = prefix + ("-" + std::to_string(id)) + ".png";
        if (m_written.contains(file))
            return m_written[file] ? file : "";
        auto& written = m_written[file] = false;
        auto const data = id > 0 ? m_program.Find({ 0, type }, { std::uint32_t(id), {} }) : std::nullopt;
        if (!data)
            return "";
        WritePng(ReadPng(*data), m_directory / file);
        written = true;
        return file;
    }

    PE const& m_program;
    PE const* m_texts;
    std::filesystem::path m_directory;
    std::map<std::string, bool> m_written;

public:
    Names m_names;
};

}

static std::optional<Bytes> Records(PE const& program) { return program.Find({ 0, "VARIANT" }, { 0, "NORMAL" }); }

bool IsBinaryStyle(PE const& program) { return Records(program) && program.Find({ 0, "CMAP" }, { 0, "CMAP" }); }

void ImportBinaryStyle(PE const& program, PE const* texts, std::filesystem::path const& directory)
{
    auto const records = Records(program);
    auto const names = program.Find({ 0, "CMAP" }, { 0, "CMAP" });
    if (!records || !names)
        throw Error("this is no visual style for Windows Vista or 7");
    std::filesystem::create_directories(directory);
    Converter converter(program, texts, directory);
    auto const classes = ReadClasses(*names);
    converter.m_names.UseThoseOf(classes);

    // Sorted by class, part and state, so that a part is before its states
    std::map<std::array<std::int32_t, 3>, std::map<std::string, std::string>> sections;

    // For each class but the first ones, which are none, the one it is based on
    if (auto const bases = program.Find({ 0, "BCMAP" }, { 0, "BCMAP" })) {
        std::size_t const count = bases->U32(0);
        if (count > classes.size())
            throw Error("this visual style has more bases than classes");
        std::size_t const first = classes.size() - count;
        for (std::size_t i = 0; i < count; ++i) {
            auto const base = bases->I32(4 + 4 * i);
            if (base >= 0 && std::size_t(base) < count && std::size_t(base) != i)
                sections[{ std::int32_t(first + i), 0, 0 }]["inherits"] = classes[first + std::size_t(base)];
        }
    }

    std::size_t count = 0;
    for (std::size_t at = 0; at + 32 <= records->Size(); ++count) {
        if (count == MaxRecords)
            throw Error("this visual style has too many settings");
        auto const field = [&](std::size_t i) { return records->I32(at + 4 * i); };
        std::int32_t const property = field(0);
        std::int32_t const type = field(1);
        std::int32_t const ofClass = field(2);
        std::array const place { ofClass, field(3), field(4) };
        std::int32_t const reference = field(5); // to a resource, instead of data
        std::size_t const size = reference ? 0 : records->U32(at + 28);
        auto const data = records->Slice(at + 32, size);
        if (ofClass < 0 || std::size_t(ofClass) >= classes.size())
            throw Error("this visual style has settings of an unknown class");
        at += 32 + (size + 7) / 8 * 8;
        auto const name = converter.m_names.Property(property);
        try {
            if (auto value = converter.Value(name, type, reference, data); !value.empty())
                sections[place].insert_or_assign(name, std::move(value));
        } catch (Error const&) {
            // One broken picture is no reason to lose the others.
        }
    }
    if (count == 0)
        throw Error("this visual style has no settings that could be read");

    std::string text = "[format]\nversion=2\n";
    for (auto const& [place, settings] : sections) {
        text += "\n[" + converter.m_names.Section(classes[std::size_t(place[0])], place[1], place[2]) + "]\n";
        for (auto const& [key, value] : settings)
            text += key + "=" + value + "\n";
    }
    if (!ConfigFile::Parse(text).Save(directory / "Style.ini"))
        throw Error("could not write to " + directory.string());
}

}
