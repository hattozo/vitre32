// SPDX-License-Identifier: BSD-2-Clause
#include "Glyphs.h"

#include <QPainter>

#include <algorithm>
#include <string_view>

namespace Vitre32 {

// For each of U+2500 to U+257F, the lines going left, up, right and down:
// 0 for none, 1 for a light one, 2 for a heavy one and 3 for a double one.
static constexpr std::string_view s_arms[] = {
    "1010", "2020", "0101", "0202", "1010", "2020", "0101", "0202", "1010", "2020", "0101", "0202", "0011", "0021", "0012", "0022", // 2500
    "1001", "2001", "1002", "2002", "0110", "0120", "0210", "0220", "1100", "2100", "1200", "2200", "0111", "0121", "0211", "0112", // 2510
    "0212", "0221", "0122", "0222", "1101", "2101", "1201", "1102", "1202", "2201", "2102", "2202", "1011", "2011", "1021", "2021", // 2520
    "1012", "2012", "1022", "2022", "1110", "2110", "1120", "2120", "1210", "2210", "1220", "2220", "1111", "2111", "1121", "2121", // 2530
    "1211", "1112", "1212", "2211", "1221", "2112", "1122", "2221", "2122", "2212", "1222", "2222", "1010", "2020", "0101", "0202", // 2540
    "3030", "0303", "0031", "0013", "0033", "3001", "1003", "3003", "0130", "0310", "0330", "3100", "1300", "3300", "0131", "0313", // 2550
    "0333", "3101", "1303", "3303", "3031", "1013", "3033", "3130", "1310", "3330", "3131", "1313", "3333", "0011", "1001", "1100", // 2560
    "0110", "0000", "0000", "0000", "1000", "0100", "0010", "0001", "2000", "0200", "0020", "0002", "1020", "0102", "2010", "0201", // 2570
};
static_assert(std::size(s_arms) == 128);

static void DrawBox(QPainter& painter, QRect const& cell, int index, QColor const& color)
{
    auto const arms = s_arms[index];
    int const light = std::max(1, cell.width() / 8);
    int const x = cell.x() + (cell.width() - light) / 2;
    int const y = cell.y() + (cell.height() - light) / 2;

    // Dashed lines have gaps instead of arms of their own.
    int const dashes = index >= 0x04 && index <= 0x07 ? 3 : index >= 0x08 && index <= 0x0b ? 4 : index >= 0x4c && index <= 0x4f ? 2 : 0;
    if (dashes) {
        bool const across = arms[0] != '0';
        int const thickness = (across ? arms[0] : arms[1]) == '2' ? light * 2 : light;
        int const length = across ? cell.width() : cell.height();
        for (int i = 0; i < dashes; ++i) {
            int const from = length * i / dashes;
            int const size = std::max(1, length * (i + 1) / dashes - from - std::max(1, length / dashes / 3));
            if (across)
                painter.fillRect(cell.x() + from, y, size, thickness, color);
            else
                painter.fillRect(x, cell.y() + from, thickness, size, color);
        }
        return;
    }
    if (index >= 0x71 && index <= 0x73) {
        painter.save();
        painter.setPen(QPen(color, light));
        if (index != 0x72)
            painter.drawLine(cell.right(), cell.top(), cell.left(), cell.bottom());
        if (index != 0x71)
            painter.drawLine(cell.left(), cell.top(), cell.right(), cell.bottom());
        painter.restore();
        return;
    }

    auto const has = [&](int arm, char kind) { return arms[std::size_t(arm)] == kind; };
    bool const doubleAcross = has(0, '3') || has(2, '3');
    bool const doubleDown = has(1, '3') || has(3, '3');
    int const gap = light + 1; // from the middle to each line of a pair
    for (int arm = 0; arm < 4; ++arm) {
        char const kind = arms[std::size_t(arm)];
        if (kind == '0')
            continue;
        bool const across = arm % 2 == 0;
        bool const before = arm < 2; // left or up
        // One line, or two of a pair.
        for (int side : { -1, 1 }) {
            if (kind != '3' && side == 1)
                break;
            int const thickness = kind == '2' ? light * 2 : light;
            int const offset = kind == '3' ? side * gap : 0;
            // How far it goes past the middle: to the far line of a pair that
            // it crosses, or only to the near one where that pair turns.
            int reach = 0;
            if (across ? doubleDown : doubleAcross) {
                bool const other = !has(across ? (side < 0 ? 1 : 3) : (side < 0 ? 0 : 2), '0');
                bool const opposite = !has(arm ^ 2, '0');
                reach = kind == '3' ? (other ? -gap : opposite ? 0 : gap) : opposite ? 0 : !has(across ? 1 : 0, '0') && !has(across ? 3 : 2, '0') ? -gap : gap;
            }
            int const middle = across ? x : y;
            int const start = across ? cell.x() : cell.y();
            int const end = across ? cell.x() + cell.width() : cell.y() + cell.height();
            int const from = before ? start : middle - reach;
            int const to = before ? middle + light + reach : end;
            // A heavy corner needs its outer edge.
            int const extra = before && kind != '3' && (has(1, '2') || has(3, '2') || has(0, '2') || has(2, '2')) ? light : 0;
            if (across)
                painter.fillRect(from, y + offset, to - from + extra, thickness, color);
            else
                painter.fillRect(x + offset, from, thickness, to - from + extra, color);
        }
    }
}

bool DrawTerminalGlyph(QPainter& painter, QRect const& cell, char32_t c, QColor const& color)
{
    if (c >= 0x2500 && c <= 0x257f) {
        DrawBox(painter, cell, int(c - 0x2500), color);
        return true;
    }
    if (c < 0x2580 || c > 0x259f)
        return false;

    int const w = cell.width();
    int const h = cell.height();
    // Eighths, rounded so that neighbors meet.
    auto const part = [&](int left, int top, int right, int bottom, QColor const& with) {
        int const x0 = w * left / 8;
        int const y0 = h * top / 8;
        painter.fillRect(cell.x() + x0, cell.y() + y0, w * right / 8 - x0, h * bottom / 8 - y0, with);
    };
    int const n = int(c - 0x2580);
    if (n == 0) {
        part(0, 0, 8, 4, color);
    } else if (n <= 8) {
        part(0, 8 - n, 8, 8, color);
    } else if (n <= 0x0f) {
        part(0, 0, 16 - n, 8, color);
    } else if (n == 0x10) {
        part(4, 0, 8, 8, color);
    } else if (n <= 0x13) {
        auto shade = color;
        shade.setAlphaF(color.alphaF() * float(n - 0x10) / 4);
        part(0, 0, 8, 8, shade);
    } else if (n == 0x14) {
        part(0, 0, 8, 1, color);
    } else if (n == 0x15) {
        part(7, 0, 8, 8, color);
    } else {
        // Quarters: 1 is the upper left, 2 the upper right, 4 and 8 below.
        static constexpr int quarters[] = { 4, 8, 1, 1 | 4 | 8, 1 | 8, 1 | 2 | 4, 1 | 2 | 8, 2, 2 | 4, 2 | 4 | 8 };
        int const which = quarters[n - 0x16];
        for (int i = 0; i < 4; ++i) {
            if (which & 1 << i)
                part(i % 2 * 4, i / 2 * 4, i % 2 * 4 + 4, i / 2 * 4 + 4, color);
        }
    }
    return true;
}

}
