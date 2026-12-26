// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QPolygon>

namespace Vitre::Drawing {

// Everything here draws hard edges, as Paint does.

enum class Fill { Outline, OutlineAndFill, Solid }; // of shapes
enum class Brush { Round, Square, Slash, Backslash };

// Calls something for every pixel of a line, both ends included.
template<typename F>
void ForLine(QPoint from, QPoint to, F const& f)
{
    int const dx = std::abs(to.x() - from.x());
    int const dy = -std::abs(to.y() - from.y());
    int const sx = from.x() < to.x() ? 1 : -1;
    int const sy = from.y() < to.y() ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        f(from);
        if (from == to)
            return;
        int const twice = 2 * error;
        if (twice >= dy) {
            error += dy;
            from.rx() += sx;
        }
        if (twice <= dx) {
            error += dx;
            from.ry() += sy;
        }
    }
}

void Line(QImage&, QPoint from, QPoint to, QColor, int width);
void Stroke(QImage&, QPoint from, QPoint to, QColor, Brush, int size);
// The color eraser: only turns one color into another.
void Replace(QImage&, QPoint from, QPoint to, QColor what, QColor with, int size);
void Spray(QImage&, QPoint, QColor, int radius);
void Curve(QImage&, QPoint from, QPoint first, QPoint second, QPoint to, QColor, int width);
void Rectangle(QImage&, QRect const&, QColor line, QColor inside, Fill, int width);
void RoundedRectangle(QImage&, QRect const&, QColor line, QColor inside, Fill, int width);
void Ellipse(QImage&, QRect const&, QColor line, QColor inside, Fill, int width);
void Polygon(QImage&, QPolygon const&, QColor line, QColor inside, Fill, int width);
// The other shapes of Windows 7, from the triangle to the lightning, in this box
inline constexpr int OtherShapes = 17;
QPolygon OtherShape(int, QRect const&);
// Its brushes with a structure of their own
enum class Texture { Oil, Crayon, Marker, Pencil, Water };
void Textured(QImage&, QPoint from, QPoint to, QColor, Texture, int size);
// All connected pixels of the same color
void Flood(QImage&, QPoint, QColor);

// What was not there before gets the background color.
QImage Resized(QImage const&, QSize, QColor background);
QImage Stretched(QImage const&, int horizontal, int vertical); // percent
QImage Skewed(QImage const&, int horizontal, int vertical, QColor background); // degrees
QImage Rotated(QImage const&, int degrees); // 90, 180 or 270
QImage Inverted(QImage const&);
QImage BlackAndWhite(QImage const&);

}
