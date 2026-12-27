// SPDX-License-Identifier: BSD-2-Clause
#include "Bytes.h"

namespace Vitre::Import {

Error::~Error() = default;

std::string FromUtf16(Bytes const& bytes, std::size_t offset, std::size_t units)
{
    std::string text;
    for (std::size_t i = 0; i < units; ++i) {
        std::uint32_t c = bytes.U16(offset + 2 * i);
        if (c == 0)
            break;
        if (c >= 0xd800 && c < 0xe000) {
            std::uint32_t const low = c < 0xdc00 && i + 1 < units ? bytes.U16(offset + 2 * i + 2) : 0;
            if (low >= 0xdc00 && low < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                ++i;
            } else {
                c = 0xfffd;
            }
        }
        if (c < 0x80) {
            text += char(c);
        } else if (c < 0x800) {
            text += char(0xc0 | c >> 6);
            text += char(0x80 | (c & 0x3f));
        } else if (c < 0x10000) {
            text += char(0xe0 | c >> 12);
            text += char(0x80 | (c >> 6 & 0x3f));
            text += char(0x80 | (c & 0x3f));
        } else {
            text += char(0xf0 | c >> 18);
            text += char(0x80 | (c >> 12 & 0x3f));
            text += char(0x80 | (c >> 6 & 0x3f));
            text += char(0x80 | (c & 0x3f));
        }
    }
    return text;
}

}
