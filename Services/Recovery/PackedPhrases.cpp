// SPDX-License-Identifier: BSD-2-Clause
#include "PackedPhrases.h"

#include <utility>

namespace Vitre::Recovery {

static constexpr int s_width = 1024;

Boot::Picture PackPhrases(Phrases const& phrases)
{
    std::string text;
    for (auto const& [english, translation] : phrases.All())
        text += english + '\t' + translation + '\n';
    // Four letters in each point
    Boot::Picture picture { s_width, int(text.size() / 4 / s_width) + 1, {} };
    picture.pixels.resize(std::size_t(picture.width) * std::size_t(picture.height));
    for (std::size_t i = 0; i < text.size(); ++i)
        picture.pixels[i / 4] |= std::uint32_t(std::uint8_t(text[i])) << (8 * (i % 4));
    return picture;
}

Phrases UnpackPhrases(Boot::Pictures const& pictures)
{
    auto const* picture = pictures.Find(PhrasesName);
    if (!picture)
        return {};
    Phrases::Map map;
    std::string english, word;
    for (auto const pixel : picture->pixels) {
        for (int shift = 0; shift < 32; shift += 8) {
            char const c = char(pixel >> shift & 255);
            if (c == '\t') {
                english = std::exchange(word, {});
            } else if (c == '\n') {
                map.emplace(std::exchange(english, {}), std::exchange(word, {}));
            } else if (c) {
                word += c;
            }
        }
    }
    return Phrases(std::move(map));
}

char32_t NextLetter(std::string_view text, std::size_t& at)
{
    auto const first = std::uint8_t(text[at++]);
    if (first < 0x80)
        return first;
    int const more = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1 : 0;
    char32_t letter = first & (0x3f >> more);
    if (more == 0)
        return 0xfffd;
    for (int i = 0; i < more; ++i) {
        if (at >= text.size() || (std::uint8_t(text[at]) & 0xc0) != 0x80)
            return 0xfffd;
        letter = letter << 6 | (std::uint8_t(text[at++]) & 0x3f);
    }
    return letter;
}

}
