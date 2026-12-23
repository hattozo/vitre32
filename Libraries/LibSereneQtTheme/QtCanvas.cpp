// SPDX-License-Identifier: BSD-2-Clause
#include "QtCanvas.h"

#include <QImage>
#include <QPainter>

namespace Serene {

void QtCanvas::FillRect(Rect const& rect, Color color)
{
    if (!rect.IsEmpty() && color.a)
        m_painter.fillRect(ToQRect(rect), ToQColor(color));
}

void QtCanvas::FillDither(Rect const& rect, Color a, Color b)
{
    if (rect.IsEmpty())
        return;
    // One textured fill: a scrollbar track has thousands of pixels.
    QImage tile(2, 2, QImage::Format_ARGB32);
    tile.setPixelColor(0, 0, ToQColor(a));
    tile.setPixelColor(1, 1, ToQColor(a));
    tile.setPixelColor(1, 0, ToQColor(b));
    tile.setPixelColor(0, 1, ToQColor(b));
    auto const origin = m_painter.brushOrigin();
    m_painter.setBrushOrigin(rect.x, rect.y);
    m_painter.fillRect(ToQRect(rect), QBrush(tile));
    m_painter.setBrushOrigin(origin);
}

}
