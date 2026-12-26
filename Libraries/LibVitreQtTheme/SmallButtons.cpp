// SPDX-License-Identifier: BSD-2-Clause
#include "SmallButtons.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

namespace Vitre {

// Bright above the middle and dark below it, as measured in a picture of the original
static void DrawPlate(QPainter& painter, QRect const& rect, std::initializer_list<QColor> colors)
{
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(rect, QColor(150, 150, 153));
    QLinearGradient light(rect.topLeft(), rect.bottomLeft());
    light.setColorAt(0, QColor(237, 245, 250));
    light.setColorAt(1, QColor(205, 236, 230));
    painter.fillRect(rect.adjusted(1, 1, -1, -1), light);
    auto const inside = rect.adjusted(2, 2, -2, -2);
    QLinearGradient back(inside.topLeft(), inside.bottomLeft());
    auto color = colors.begin();
    back.setColorAt(0, *color++);
    back.setColorAt(0.28, *color++);
    back.setColorAt(0.38, *color++);
    back.setColorAt(0.55, *color++);
    back.setColorAt(1, *color);
    painter.fillRect(inside, back);
}

static void DrawInk(QPainter& painter, QPainterPath const& path, double width)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 60, 90), width + 1.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(path);
    painter.setPen(QPen(QColor(245, 245, 248), width, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(path);
    painter.setRenderHint(QPainter::Antialiasing, false);
}

void DrawFindButton(QPainter& painter, QRect const& rect, bool isCross)
{
    painter.save();
    DrawPlate(painter, rect, { QColor(181, 188, 247), QColor(144, 157, 236), QColor(29, 83, 205), QColor(30, 92, 191), QColor(65, 200, 230) });
    QPainterPath path;
    QPointF const middle = QRectF(rect).center();
    if (isCross) {
        path.moveTo(middle + QPointF(-4, -4));
        path.lineTo(middle + QPointF(4, 4));
        path.moveTo(middle + QPointF(4, -4));
        path.lineTo(middle + QPointF(-4, 4));
    } else {
        path.addEllipse(middle + QPointF(1.7, -2.2), 3.9, 3.9);
        path.moveTo(middle + QPointF(-1.4, 1.2));
        path.lineTo(middle + QPointF(-5.6, 5.2));
    }
    DrawInk(painter, path, 1.9);
    painter.restore();
}

void DrawReloadButton(QPainter& painter, QRect const& rect)
{
    painter.save();
    DrawPlate(painter, rect, { QColor(140, 213, 165), QColor(96, 197, 127), QColor(16, 146, 41), QColor(4, 150, 4), QColor(100, 200, 40) });
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(QRectF(rect).center());
    // Two arrows, one up and one down
    for (int i = 0; i < 2; ++i) {
        QPainterPath arrow;
        arrow.moveTo(-3.6, 5.2);
        arrow.lineTo(-7.2, -0.6);
        arrow.lineTo(-5, -0.6);
        arrow.cubicTo(-4.8, -4, -3.6, -6, -1.4, -6.8);
        arrow.lineTo(-0.6, -5);
        arrow.cubicTo(-2, -4, -2.5, -2.8, -2.3, -0.6);
        arrow.lineTo(0, -0.6);
        arrow.closeSubpath();
        painter.setPen(QPen(QColor(0, 60, 0, 80), 1));
        painter.setBrush(QColor(240, 246, 240));
        painter.drawPath(arrow);
        painter.rotate(180);
    }
    painter.restore();
}

}
