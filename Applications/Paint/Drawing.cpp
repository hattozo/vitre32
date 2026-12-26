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

static QPolygon FromPath(QPainterPath const& path) { return path.toFillPolygon().toPolygon(); }

QPolygon OtherShape(int shape, QRect const& box)
{
    // Places within the box, in hundredths
    auto const at = [&](double x, double y) { return QPoint(box.x() + int(std::lround(x / 100 * (box.width() - 1))), box.y() + int(std::lround(y / 100 * (box.height() - 1)))); };
    auto const all = [&](std::initializer_list<std::pair<double, double>> points) {
        QPolygon polygon;
        for (auto const& [x, y] : points)
            polygon << at(x, y);
        return polygon;
    };
    auto const star = [&](int points, double inner) {
        QPolygon polygon;
        for (int i = 0; i < 2 * points; ++i) {
            double const angle = i * M_PI / points;
            double const radius = i % 2 ? inner : 50;
            polygon << at(50 + std::sin(angle) * radius, 50 - std::cos(angle) * radius);
        }
        return polygon;
    };
    QPainterPath path;
    auto const place = [&](double x, double y) { return QPointF(at(x, y)); };
    switch (shape) {
    case 0:
        return all({ { 50, 0 }, { 100, 100 }, { 0, 100 } });
    case 1:
        return all({ { 0, 0 }, { 100, 100 }, { 0, 100 } });
    case 2:
        return all({ { 50, 0 }, { 100, 50 }, { 50, 100 }, { 0, 50 } });
    case 3:
        return all({ { 50, 0 }, { 100, 38 }, { 81, 100 }, { 19, 100 }, { 0, 38 } });
    case 4:
        return all({ { 50, 0 }, { 100, 25 }, { 100, 75 }, { 50, 100 }, { 0, 75 }, { 0, 25 } });
    case 5:
        return all({ { 0, 25 }, { 50, 25 }, { 50, 0 }, { 100, 50 }, { 50, 100 }, { 50, 75 }, { 0, 75 } });
    case 6:
        return all({ { 100, 25 }, { 50, 25 }, { 50, 0 }, { 0, 50 }, { 50, 100 }, { 50, 75 }, { 100, 75 } });
    case 7:
        return all({ { 25, 100 }, { 25, 50 }, { 0, 50 }, { 50, 0 }, { 100, 50 }, { 75, 50 }, { 75, 100 } });
    case 8:
        return all({ { 25, 0 }, { 25, 50 }, { 0, 50 }, { 50, 100 }, { 100, 50 }, { 75, 50 }, { 75, 0 } });
    case 9:
        return star(4, 18);
    case 10:
        return star(5, 20);
    case 11:
        return star(6, 29);
    case 12: {
        // A box with round corners and a tail
        double const rx = 8;
        double const ry = 8;
        path.moveTo(place(rx, 0));
        path.lineTo(place(100 - rx, 0));
        path.quadTo(place(100, 0), place(100, ry));
        path.lineTo(place(100, 75 - ry));
        path.quadTo(place(100, 75), place(100 - rx, 75));
        path.lineTo(place(42, 75));
        path.lineTo(place(22, 100));
        path.lineTo(place(18, 75));
        path.lineTo(place(rx, 75));
        path.quadTo(place(0, 75), place(0, 75 - ry));
        path.lineTo(place(0, ry));
        path.quadTo(place(0, 0), place(rx, 0));
        return FromPath(path);
    }
    case 13: {
        QPainterPath tail;
        tail.addPolygon(QPolygonF(all({ { 20, 60 }, { 45, 70 }, { 14, 100 } })));
        path.addEllipse(QRectF(place(0, 0), place(100, 80)));
        return FromPath(path.united(tail).simplified());
    }
    case 14: {
        for (auto const& [x, y, r] : { std::tuple { 25, 32, 20 }, { 45, 22, 21 }, { 68, 24, 20 }, { 82, 42, 18 }, { 70, 58, 20 }, { 45, 62, 20 }, { 20, 52, 19 }, { 50, 42, 26 } }) {
            QPainterPath puff;
            puff.addEllipse(QRectF(place(x - r, y - r), place(x + r, y + r)));
            path = path.united(puff);
        }
        // The two bubbles are parts of their own, for which one line leads there and back.
        auto polygon = FromPath(path.simplified());
        for (auto const& [x, y, r] : { std::tuple { 17, 84, 6 }, { 8, 95, 4 } }) {
            QPainterPath bubble;
            bubble.addEllipse(QRectF(place(x - r, y - r), place(x + r, y + r)));
            auto const last = polygon.isEmpty() ? QPoint() : polygon.last();
            polygon << FromPath(bubble) << last;
        }
        return polygon;
    }
    case 15:
        path.moveTo(place(50, 100));
        path.cubicTo(place(-22, 48), place(4, -18), place(50, 18));
        path.cubicTo(place(96, -18), place(122, 48), place(50, 100));
        return FromPath(path);
    default:
        return all({ { 39, 0 }, { 58, 27 }, { 51, 30 }, { 75, 55 }, { 68, 58 }, { 100, 100 }, { 46, 68 }, { 55, 63 }, { 24, 42 }, { 34, 37 }, { 0, 18 } });
    }
}

// Always the same for the same numbers, from 0 to 255: paper has its grain at one place.
static unsigned Grain(int x, int y)
{
    auto value = unsigned(x) * 374761393u + unsigned(y) * 668265263u;
    value = (value ^ value >> 13) * 1274126177u;
    return (value ^ value >> 16) & 255;
}

void Textured(QImage& image, QPoint from, QPoint to, QColor color, Texture texture, int size)
{
    double const radius = size / 2.0;
    auto const ink = color.rgb();
    ForLine(from, to, [&](QPoint point) {
        auto const box = Around(point, size) & image.rect();
        for (int y = box.top(); y <= box.bottom(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = box.left(); x <= box.right(); ++x) {
                double const dx = x - point.x();
                double const dy = y - point.y();
                double const away = std::sqrt(dx * dx + dy * dy) / radius;
                if (away > 1)
                    continue;
                // Going over the same place again must not change it any more, as each
                // point of a stroke does so. Hence nothing is random, and what shines
                // through only gets as dark as this.
                auto const tint = [&](double strength) {
                    auto const mixed = [strength](int own, int below) { return std::min(below, int(255 - (255 - own) * strength)); };
                    line[x] = qRgb(mixed(qRed(ink), qRed(line[x])), mixed(qGreen(ink), qGreen(line[x])), mixed(qBlue(ink), qBlue(line[x])));
                };
                switch (texture) {
                case Texture::Oil: // Bristles: some of them carry no paint.
                    if (Grain(int(dx) + 64, int(dy) + 64) > 60 + unsigned(120 * away))
                        line[x] = ink;
                    break;
                case Texture::Crayon:
                    if (Grain(x, y) > 70 + unsigned(130 * away * away))
                        line[x] = ink;
                    break;
                case Texture::Pencil:
                    if (Grain(x, y) > 120 + unsigned(110 * away))
                        tint(0.75);
                    break;
                case Texture::Marker:
                    tint(0.6);
                    break;
                case Texture::Water:
                    tint(0.55 * (1 - away * away) + 0.12 + Grain(x / 3, y / 3) / 255.0 * 0.1);
                    break;
                }
            }
        }
    });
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
