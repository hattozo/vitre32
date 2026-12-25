// SPDX-License-Identifier: BSD-2-Clause
#include "QtCanvas.h"

#include <QImage>
#include <QImage>
#include <QPainter>
#include <QPixmap>

namespace Vitre {

void QtCanvas::FillRect(Rect const& rect, Color color)
{
    if (!rect.IsEmpty() && color.a)
        m_painter.fillRect(ToQRect(rect), ToQColor(color));
}

void QtCanvas::DrawPixels(Rect const& rect, std::uint32_t const* pixels)
{
    if (!rect.IsEmpty())
        m_painter.drawImage(rect.x, rect.y, QImage(reinterpret_cast<uchar const*>(pixels), rect.width, rect.height, rect.width * 4, QImage::Format_ARGB32_Premultiplied));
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

QPixmap Brightened(QPixmap const& icon)
{
    auto image = icon.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            auto const lighter = [](int value) { return qMin(255, int(float(value) * 1.2f)); };
            line[x] = qRgba(lighter(qRed(line[x])), lighter(qGreen(line[x])), lighter(qBlue(line[x])), qAlpha(line[x]));
        }
    }
    return QPixmap::fromImage(image); // keeps the device pixel ratio
}

void DrawLiftedIcon(QPainter& painter, QPoint at, QPixmap const& icon, Color behind, bool brighten)
{
    auto shadow = icon;
    QPainter shadowPainter(&shadow);
    shadowPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    shadowPainter.fillRect(shadow.rect(), ToQColor(behind.Darkened(0.7f)));
    shadowPainter.end();
    painter.drawPixmap(at + QPoint(1, 1), shadow);
    if (!brighten) {
        painter.drawPixmap(at - QPoint(1, 1), icon);
        return;
    }
    painter.drawPixmap(at - QPoint(1, 1), Brightened(icon));
}

}
