// SPDX-License-Identifier: BSD-2-Clause
#include "SnipView.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPathStroker>

#include <algorithm>
#include <utility>

namespace Vitre {

static constexpr QSizeF s_marker(6, 17); // as measured

SnipView::SnipView(QImage image, QPolygonF const& outline, QColor ink)
    : m_image(std::move(image))
{
    setFixedSize(m_image.width() + 2 * Margin, m_image.height() + 2 * Margin);
    setAttribute(Qt::WA_OpaquePaintEvent);
    if (ink.isValid() && !outline.isEmpty()) {
        auto points = outline.translated(Margin + 0.5, Margin + 0.5);
        points << points.first();
        m_lines << Line { points, ink, { 1, 1 }, true, false, {} };
    }
    UpdatePointer();
}

// A dot as large and in the color of what is drawn
void SnipView::UpdatePointer()
{
    if (m_tool == Tool::Eraser) {
        setCursor(Qt::PointingHandCursor);
        return;
    }
    QPixmap dot(32, 32);
    dot.fill(Qt::transparent);
    QPainter painter(&dot);
    QSizeF const tip = m_tool == Tool::Highlighter ? s_marker : QSizeF(m_pen.width, m_pen.width);
    QRectF const area(16 - tip.width() / 2, 16 - tip.height() / 2, tip.width(), tip.height());
    auto const color = m_tool == Tool::Highlighter ? QColor(Qt::yellow) : m_pen.color;
    if (m_tool == Tool::Pen && !m_pen.isChisel && m_pen.width > 2) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(area);
    } else {
        painter.fillRect(area.toAlignedRect(), color);
    }
    painter.end();
    setCursor(QCursor(dot, 16, 16));
}

void SnipView::SetTool(Tool tool)
{
    m_tool = tool;
    UpdatePointer();
}

void SnipView::SetPen(SnipPen const& pen)
{
    m_pen = pen;
    SetTool(Tool::Pen);
}

// The tip of a highlighter is a rectangle that never turns: from one point to the next, it
// covers what is between both.
void SnipView::Extend(Line& line, QPointF point)
{
    auto const tipAt = [&](QPointF at) { return QRectF(at.x() - line.tip.width() / 2, at.y() - line.tip.height() / 2, line.tip.width(), line.tip.height()); };
    if (!line.isRound) {
        auto const to = tipAt(point);
        QPainterPath step;
        if (line.points.isEmpty()) {
            step.addRect(to);
        } else {
            auto const from = tipAt(line.points.last());
            bool const goesRight = to.x() >= from.x();
            auto const& left = goesRight ? from : to;
            auto const& right = goesRight ? to : from;
            step.addPolygon(right.y() >= left.y() ? QPolygonF({ left.topLeft(), left.topRight(), right.topRight(), right.bottomRight(), right.bottomLeft(), left.bottomLeft() })
                                                  : QPolygonF({ left.topLeft(), right.topLeft(), right.topRight(), right.bottomRight(), left.bottomRight(), left.bottomLeft() }));
            step.closeSubpath();
        }
        line.shape.setFillRule(Qt::WindingFill);
        line.shape.addPath(step);
    }
    line.points << point;
}

void SnipView::Draw(QPainter& painter, Line const& line)
{
    painter.save();
    if (line.isMarker)
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    if (!line.isRound) {
        painter.fillPath(line.shape, line.color);
    } else {
        painter.setRenderHint(QPainter::Antialiasing, line.tip.width() > 1);
        painter.setPen(QPen(line.color, line.tip.width(), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (line.points.size() == 1)
            painter.drawPoint(line.points.first());
        else
            painter.drawPolyline(line.points);
    }
    painter.restore();
}

QRectF SnipView::BoundsOf(Line const& line)
{
    double const reach = std::max(line.tip.width(), line.tip.height()) / 2 + 1;
    return QPolygonF(line.points).boundingRect().adjusted(-reach, -reach, reach, reach);
}

QImage SnipView::Result() const
{
    QRectF area(Margin, Margin, m_image.width(), m_image.height());
    for (auto const& line : m_lines) {
        if (line.tip.width() > 1)
            area |= BoundsOf(line);
    }
    auto const all = area.toAlignedRect().intersected(rect());
    QImage result(all.size(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::white);
    QPainter painter(&result);
    painter.translate(-all.topLeft());
    painter.drawImage(Margin, Margin, m_image);
    for (auto const& line : m_lines)
        Draw(painter, line);
    painter.end();
    return result.convertToFormat(QImage::Format_RGB32);
}

void SnipView::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.setClipRegion(event->region());
    painter.fillRect(event->rect(), Qt::white);
    painter.drawImage(Margin, Margin, m_image);
    for (auto const& line : m_lines) {
        if (BoundsOf(line).intersects(event->rect()))
            Draw(painter, line);
    }
}

void SnipView::Erase(QPointF point)
{
    auto const before = m_lines.size();
    m_lines.removeIf([&](Line const& line) {
        if (!line.isRound)
            return line.shape.intersects(QRectF(point.x() - 3, point.y() - 3, 6, 6));
        QPainterPath path;
        path.addPolygon(QPolygonF(line.points));
        QPainterPathStroker stroker;
        stroker.setWidth(std::max(line.tip.width(), 8.0));
        return stroker.createStroke(path).contains(point) || (line.points.size() == 1 && QLineF(line.points.first(), point).length() < std::max(line.tip.width(), 8.0));
    });
    if (m_lines.size() == before)
        return;
    m_isModified = true;
    update();
    Q_EMIT Changed();
}

void SnipView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_isDrawing = true;
    if (m_tool == Tool::Eraser) {
        Erase(event->position());
        return;
    }
    bool const isMarker = m_tool == Tool::Highlighter;
    Line line { {}, isMarker ? QColor(Qt::yellow) : m_pen.color, isMarker ? s_marker : QSizeF(m_pen.width, m_pen.width), !isMarker && !m_pen.isChisel, isMarker, {} };
    Extend(line, event->position());
    m_lines << line;
    m_isModified = true;
    update(BoundsOf(m_lines.last()).toAlignedRect());
}

void SnipView::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_isDrawing)
        return;
    if (m_tool == Tool::Eraser) {
        Erase(event->position());
        return;
    }
    auto& line = m_lines.last();
    double const reach = std::max(line.tip.width(), line.tip.height()) / 2 + 2;
    auto const from = line.points.last();
    Extend(line, event->position());
    update(QRectF(from, event->position()).normalized().adjusted(-reach, -reach, reach, reach).toAlignedRect());
}

void SnipView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && std::exchange(m_isDrawing, false))
        Q_EMIT Changed();
}

}
