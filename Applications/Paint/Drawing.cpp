// SPDX-License-Identifier: BSD-2-Clause
#include "Drawing.h"

#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QTransform>

#include <cmath>
#include <vector>

namespace Vitre::Drawing {

static void SetPixel(QImage& image, QPoint point, QRgb color)
{
    if (image.rect().contains(point))
        reinterpret_cast<QRgb*>(image.scanLine(point.y()))[point.x()] = color;
}

// The square of a brush of this size around a point
static QRect Around(QPoint point, int size) { return { point.x() - size / 2, point.y() - size / 2, size, size }; }

static QPen PenFor(QColor const& color, int width) { return QPen(color, std::max(1, width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }

void Line(QImage& image, QPoint from, QPoint to, QColor color, int width)
{
    if (width <= 1)
        ForLine(from, to, [&](QPoint point) { SetPixel(image, point, color.rgb()); });
    else
        Stroke(image, from, to, color, Brush::Round, width);
}

void Stroke(QImage& image, QPoint from, QPoint to, QColor color, Brush brush, int size)
{
    if (size <= 1) {
        Line(image, from, to, color, 1);
        return;
    }
    QPainter painter(&image);
    ForLine(from, to, [&](QPoint point) {
        auto const box = Around(point, size);
        switch (brush) {
        case Brush::Square:
            painter.fillRect(box, color);
            break;
        case Brush::Round:
            // Qt's small circles are not round.
            for (int y = 0; y < size; ++y) {
                double const dy = y + 0.5 - size / 2.0;
                int const half = int(std::floor(std::sqrt(std::max(0.0, size * size / 4.0 - dy * dy)) + 0.5));
                int const middle = 2 * box.x() + size;
                int const left = (middle - 2 * half) / 2;
                painter.fillRect(left, box.y() + y, std::max(size % 2 ? 1 : 2, 2 * half + (size % 2 ? 0 : 0)), 1, color);
            }
            break;
        case Brush::Slash:
        case Brush::Backslash:
            for (int i = 0; i < size; ++i)
                painter.fillRect(box.x() + i, brush == Brush::Slash ? box.bottom() - i : box.y() + i, 1, 1, color);
            break;
        }
    });
}

void Replace(QImage& image, QPoint from, QPoint to, QColor what, QColor with, int size)
{
    ForLine(from, to, [&](QPoint point) {
        auto const box = Around(point, size) & image.rect();
        for (int y = box.top(); y <= box.bottom(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = box.left(); x <= box.right(); ++x) {
                if (line[x] == what.rgb())
                    line[x] = with.rgb();
            }
        }
    });
}

void Spray(QImage& image, QPoint at, QColor color, int radius)
{
    auto& random = *QRandomGenerator::global();
    for (int i = 0; i < radius * 2; ++i) {
        int const x = random.bounded(-radius, radius + 1);
        int const y = random.bounded(-radius, radius + 1);
        if (x * x + y * y <= radius * radius)
            SetPixel(image, at + QPoint(x, y), color.rgb());
    }
}

void Curve(QImage& image, QPoint from, QPoint first, QPoint second, QPoint to, QColor color, int width)
{
    static constexpr int steps = 100;
    QPoint last = from;
    for (int i = 1; i <= steps; ++i) {
        double const t = double(i) / steps;
        double const u = 1 - t;
        auto const point = (QPointF(from) * u * u * u + QPointF(first) * 3 * u * u * t + QPointF(second) * 3 * u * t * t + QPointF(to) * t * t * t).toPoint();
        Line(image, last, point, color, width);
        last = point;
    }
}

// Runs `draw` with a pen and a brush for this kind of shape.
template<typename F>
static void Shape(QImage& image, QColor const& line, QColor const& inside, Fill fill, int width, F const& draw)
{
    QPainter painter(&image);
    painter.setPen(fill == Fill::Solid ? PenFor(inside, 1) : PenFor(line, width));
    painter.setBrush(fill == Fill::Outline ? QBrush() : QBrush(inside));
    draw(painter);
}

void Rectangle(QImage& image, QRect const& rect, QColor line, QColor inside, Fill fill, int width)
{
    // Its lines are inside of it, and its corners sharp.
    QPainter painter(&image);
    int const edge = fill == Fill::Solid ? 0 : std::min(width, std::min(rect.width(), rect.height()));
    if (fill != Fill::Outline)
        painter.fillRect(rect.adjusted(edge, edge, -edge, -edge), inside);
    if (edge) {
        painter.fillRect(rect.x(), rect.y(), rect.width(), edge, line);
        painter.fillRect(rect.x(), rect.bottom() - edge + 1, rect.width(), edge, line);
        painter.fillRect(rect.x(), rect.y(), edge, rect.height(), line);
        painter.fillRect(rect.right() - edge + 1, rect.y(), edge, rect.height(), line);
    }
}

void RoundedRectangle(QImage& image, QRect const& rect, QColor line, QColor inside, Fill fill, int width)
{
    Shape(image, line, inside, fill, width, [&](QPainter& painter) { painter.drawRoundedRect(rect.adjusted(0, 0, -1, -1), 8, 8); });
}

void Ellipse(QImage& image, QRect const& rect, QColor line, QColor inside, Fill fill, int width)
{
    Shape(image, line, inside, fill, width, [&](QPainter& painter) { painter.drawEllipse(rect.adjusted(0, 0, -1, -1)); });
}

void Polygon(QImage& image, QPolygon const& polygon, QColor line, QColor inside, Fill fill, int width)
{
    Shape(image, line, inside, fill, width, [&](QPainter& painter) { painter.drawPolygon(polygon); });
}

void Flood(QImage& image, QPoint start, QColor color)
{
    if (!image.rect().contains(start))
        return;
    auto const target = image.pixel(start);
    auto const with = color.rgb();
    if (target == with)
        return;
    // Whole runs of a line at once
    std::vector<QPoint> todo { start };
    while (!todo.empty()) {
        auto const point = todo.back();
        todo.pop_back();
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(point.y()));
        if (line[point.x()] != target)
            continue;
        int left = point.x();
        int right = point.x();
        while (left > 0 && line[left - 1] == target)
            --left;
        while (right + 1 < image.width() && line[right + 1] == target)
            ++right;
        std::fill(line + left, line + right + 1, with);
        for (int const y : { point.y() - 1, point.y() + 1 }) {
            if (y < 0 || y >= image.height())
                continue;
            auto const* other = reinterpret_cast<QRgb const*>(image.constScanLine(y));
            for (int x = left; x <= right; ++x) {
                if (other[x] == target && (x == left || other[x - 1] != target))
                    todo.push_back({ x, y });
            }
        }
    }
}

QImage Resized(QImage const& image, QSize size, QColor background)
{
    QImage result(size, QImage::Format_RGB32);
    result.fill(background);
    QPainter(&result).drawImage(0, 0, image);
    return result;
}

QImage Stretched(QImage const& image, int horizontal, int vertical)
{
    return image.scaled(std::max(1, image.width() * horizontal / 100), std::max(1, image.height() * vertical / 100), Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

QImage Skewed(QImage const& image, int horizontal, int vertical, QColor background)
{
    auto const skew = [&](QImage const& from, int degrees, bool isVertical) {
        if (degrees == 0)
            return from;
        double const slope = std::tan(degrees * M_PI / 180);
        int const length = isVertical ? from.width() : from.height();
        int const extra = int(std::ceil(std::abs(slope) * length));
        QImage result(from.width() + (isVertical ? 0 : extra), from.height() + (isVertical ? extra : 0), QImage::Format_RGB32);
        result.fill(background);
        QPainter painter(&result);
        for (int i = 0; i < length; ++i) {
            int const offset = int(std::abs(slope) * (slope > 0 ? length - 1 - i : i));
            if (isVertical)
                painter.drawImage(QPoint(i, slope > 0 ? extra - offset - (extra ? 1 : 0) : offset), from, QRect(i, 0, 1, from.height()));
            else
                painter.drawImage(QPoint(offset, i), from, QRect(0, i, from.width(), 1));
        }
        return result;
    };
    return skew(skew(image, horizontal, false), vertical, true);
}

QImage Rotated(QImage const& image, int degrees) { return image.transformed(QTransform().rotate(degrees)).convertToFormat(QImage::Format_RGB32); }

QImage Inverted(QImage const& image)
{
    auto result = image;
    result.invertPixels();
    return result;
}

QImage BlackAndWhite(QImage const& image) { return image.convertToFormat(QImage::Format_Mono, Qt::MonoOnly | Qt::ThresholdDither).convertToFormat(QImage::Format_RGB32); }

}
