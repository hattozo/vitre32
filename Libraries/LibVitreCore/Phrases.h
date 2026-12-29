// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <array>
#include <map>
#include <string>
#include <string_view>

namespace Vitre {

// What our scripts say, such as "The file system on /dev/sda2 is damaged.", in the language
// of the desktop. They only know English, so the sentences are recognized afterwards.
class Phrases {
public:
    // Sentences with %1 for what is put in, and their translations
    using Map = std::map<std::string, std::string, std::less<>>;

    Phrases() = default;
    explicit Phrases(Map map)
        : m_map(std::move(map))
    {
    }
    // All that they can say. Empty for English
    static Phrases ForLanguage();

    // As it is if nobody knows it. Each line counts for itself.
    std::string Of(std::string const&) const;
    Map const& All() const { return m_map; }

private:
    std::string OfLine(std::string const&, int depth) const;

    Map m_map;
};

}
