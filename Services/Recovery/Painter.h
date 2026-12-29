// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Desk.h"
#include "MemoryTest.h"

#include <Pictures.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Vitre::Recovery {

// Letters that MakeRecovery has drawn, as nothing is there that could read a font. Only
// those of ASCII; all others are question marks.
class Letters {
public:
    Letters(Boot::Pictures const&, std::string const& font);
    int WidthOf(std::string_view) const;
    int Baseline() const { return m_baseline; }
    // Lines that are no wider. Words are never cut, but for those that are too long.
    std::vector<std::string> Wrap(std::string_view, int width) const;

    struct Paper {
        std::uint32_t* pixels;
        int width;
        int height;
    };
    // `y` is that of the baseline.
    void Draw(Paper const&, int x, int y, std::string_view, Color, Rect const& clip) const;

private:
    int IndexOf(char character) const { return character > ' ' && character < 127 ? character - ' ' : character == ' ' ? 0 : '?' - ' '; }

    Boot::Picture const* m_sheet;
    std::vector<int> m_widths;
    int m_baseline { 0 };
};

class Painter {
public:
    explicit Painter(Boot::Pictures const&);

    // `ticks` is for what moves by itself.
    void Paint(Letters::Paper const&, Desk&, int ticks) const;
    void Paint(Letters::Paper const&, MemoryTest const&) const;
    // The pointer, with its tip there
    void PaintPointer(Letters::Paper const&, int x, int y, bool isHand) const;
    static constexpr int PointerSize = 32;

private:
    void PaintWindow(Letters::Paper const&, Desk const&, Window&, bool isLast, int ticks) const;
    void PaintItem(Letters::Paper const&, Item&, Rect const& place, bool isFocused, bool isPressed, int ticks) const;
    void PaintPicture(Letters::Paper const&, std::string const& name, int x, int y) const;
    void PaintScrollBar(Letters::Paper const&, Item const&, Rect const& place) const;

    Boot::Pictures const& m_pictures;
    Letters m_regular;
    Letters m_bold;
    Letters m_headline;
    Letters m_console;
};

}
