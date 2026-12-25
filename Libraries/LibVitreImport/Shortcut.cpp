// SPDX-License-Identifier: BSD-2-Clause
#include "Shortcut.h"

namespace Vitre::Import {

// In the code page of whoever made it, which nobody knows.
static std::string FromAnsi(Bytes const& data, std::size_t offset, std::size_t most)
{
    std::string text;
    for (std::size_t i = 0; i < most; ++i) {
        auto const c = data.U8(offset + i);
        if (!c)
            break;
        if (c < 0x80) {
            text += char(c);
        } else {
            text += char(0xc0 | c >> 6);
            text += char(0x80 | (c & 0x3f));
        }
    }
    return text;
}

Shortcut ReadShortcut(Bytes const& data)
{
    enum { HasTargetIds = 1, HasLinkInfo = 2, HasDescription = 4, HasRelativePath = 8, HasDirectory = 0x10, HasArguments = 0x20, HasIcon = 0x40, IsUnicode = 0x80 };
    static constexpr std::size_t headerSize = 0x4c;
    if (data.U32(0) != headerSize || data.U32(4) != 0x00021401)
        throw Error("not a shortcut");
    auto const flags = data.U32(0x14);
    Shortcut shortcut;
    std::size_t at = headerSize;
    if (flags & HasTargetIds)
        at += 2 + data.U16(at);
    if (flags & HasLinkInfo) {
        auto const info = data.Slice(at, data.U32(at));
        at += info.Size();
        enum { IsLocal = 1 };
        if (info.U32(8) & IsLocal) {
            bool const isUnicode = info.U32(4) >= 0x24;
            auto const read = [&](std::size_t ansi, std::size_t unicode) {
                if (isUnicode && info.U32(unicode)) {
                    auto const start = info.U32(unicode);
                    return FromUtf16(info, start, info.From(start).Size() / 2);
                }
                auto const start = info.U32(ansi);
                return start ? FromAnsi(info, start, info.From(start).Size()) : std::string();
            };
            shortcut.target = read(0x10, 0x1c) + read(0x18, 0x20);
        }
    }
    for (auto const flag : { HasDescription, HasRelativePath, HasDirectory, HasArguments, HasIcon }) {
        if (!(flags & std::uint32_t(flag)))
            continue;
        std::size_t const length = data.U16(at);
        at += 2;
        auto const text = flags & IsUnicode ? FromUtf16(data, at, length) : FromAnsi(data, at, length);
        at += flags & IsUnicode ? 2 * length : length;
        if (flag == HasDescription)
            shortcut.description = text;
        else if (flag == HasIcon)
            shortcut.icon = text;
    }
    return shortcut;
}

}
