// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QRect>

class QPainter;

namespace Vitre32 {

// Draws lines, boxes and blocks (U+2500 to U+259F) so that they fill the cell
// and join their neighbors, which a font's own don't with space between the
// lines. False for every other character.
bool DrawTerminalGlyph(QPainter&, QRect const& cell, char32_t, QColor const&);

}
