// SPDX-License-Identifier: BSD-2-Clause
#include "ResourceWriter.h"

#include <algorithm>

namespace Vitre::Import {

static constexpr std::uint32_t Marked = 0x80000000; // a name, or a table instead of data

static void Put16(ResourceWriter::Data& data, std::size_t value)
{
    data.push_back(std::uint8_t(value));
    data.push_back(std::uint8_t(value >> 8));
}
static void Put32(ResourceWriter::Data& data, std::size_t value)
{
    Put16(data, value);
    Put16(data, value >> 16);
}

bool ResourceWriter::Order::operator()(Name const& a, Name const& b) const
{
    if (a.text.empty() != b.text.empty())
        return !a.text.empty();
    return a.text.empty() ? a.id < b.id : a.text < b.text;
}

void ResourceWriter::Add(Name const& type, Name const& name, std::uint32_t language, Data data) { m_types[type][name][language] = std::move(data); }

ResourceWriter::Data ResourceWriter::Finish(std::uint32_t address) const
{
    // The tables of types, names and languages come first, then one entry for each
    // resource, then the names, and then the data.
    std::size_t namesAt = 16 + 8 * m_types.size();
    std::size_t languagesAt = namesAt;
    std::size_t entriesAt = 0;
    std::size_t count = 0;
    for (auto const& [type, names] : m_types) {
        languagesAt += 16 + 8 * names.size();
        for (auto const& [name, languages] : names) {
            entriesAt += 16 + 8 * languages.size();
            count += languages.size();
        }
    }
    entriesAt += languagesAt;
    std::size_t const textsAt = entriesAt + 16 * count;

    Data types;
    Data names;
    Data languages;
    Data entries;
    Data texts;
    Data data;
    auto const table = [](Data& out, auto const& all) {
        Put32(out, 0);
        Put32(out, 0);
        Put32(out, 0);
        std::size_t texts = 0;
        if constexpr (requires { all.begin()->first.text; })
            texts = std::size_t(std::count_if(all.begin(), all.end(), [](auto const& entry) { return !entry.first.text.empty(); }));
        Put16(out, texts);
        Put16(out, all.size() - texts);
    };
    auto const write = [&](Data& out, Name const& name) {
        if (name.text.empty()) {
            Put32(out, name.id);
            return;
        }
        Put32(out, (textsAt + texts.size()) | Marked);
        Put16(texts, name.text.size());
        for (char const c : name.text)
            Put16(texts, std::uint8_t(c) < 128 ? std::uint8_t(c) : '?');
    };
    // Where the data begins is only known once all names are written.
    std::vector<std::pair<std::size_t, std::size_t>> places;
    table(types, m_types);
    for (auto const& [type, ofType] : m_types) {
        write(types, type);
        Put32(types, (namesAt + names.size()) | Marked);
        table(names, ofType);
        for (auto const& [name, ofName] : ofType) {
            write(names, name);
            Put32(names, (languagesAt + languages.size()) | Marked);
            table(languages, ofName);
            for (auto const& [language, resource] : ofName) {
                Put32(languages, language);
                Put32(languages, entriesAt + 16 * places.size());
                places.emplace_back(data.size(), resource.size());
                data.insert(data.end(), resource.begin(), resource.end());
                data.resize((data.size() + 7) / 8 * 8);
            }
        }
    }
    std::size_t const dataAt = (textsAt + texts.size() + 7) / 8 * 8;
    if (dataAt + data.size() > 1u << 30)
        throw Error("too many resources");
    for (auto const& [at, size] : places) {
        Put32(entries, address + dataAt + at);
        Put32(entries, size);
        Put32(entries, 0);
        Put32(entries, 0);
    }
    Data all = std::move(types);
    for (auto const* part : { &names, &languages, &entries, &texts })
        all.insert(all.end(), part->begin(), part->end());
    all.resize(dataAt);
    all.insert(all.end(), data.begin(), data.end());
    return all;
}

}
