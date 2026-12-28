// SPDX-License-Identifier: BSD-2-Clause
#include "PenPicture.h"

#include <LibVitreCore/XdgPaths.h>

#include <QPainter>
#include <QPainterPath>

namespace Vitre {

PenPicture::PenPicture(Shows shows, QWidget* parent)
    : QWidget(parent)
    , m_shows(shows)
{
}

QPoint PenPicture::UpperButton() const { return { width() / 2, height() * 62 / 100 }; }
QPoint PenPicture::LowerButton() const { return { width() / 2, height() * 73 / 100 }; }

void PenPicture::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (m_shows == Shows::Eraser) {
        painter.translate(0, height());
        painter.scale(1, -1);
    }
    double const w = width();
    double const h = height();
    double const middle = w / 2;
    // Half of its width at several heights: the end, the body, the grip and the tip
    QPainterPath body;
    body.moveTo(middle - w * 0.22, h * 0.07);
    body.quadTo(middle, h * -0.01, middle + w * 0.22, h * 0.07);
    body.cubicTo(middle + w * 0.36, h * 0.3, middle + w * 0.38, h * 0.45, middle + w * 0.36, h * 0.55);
    body.cubicTo(middle + w * 0.46, h * 0.65, middle + w * 0.46, h * 0.78, middle + w * 0.40, h * 0.84);
    body.lineTo(middle + w * 0.12, h * 0.955);
    body.lineTo(middle - w * 0.12, h * 0.955);
    body.lineTo(middle - w * 0.40, h * 0.84);
    body.cubicTo(middle - w * 0.46, h * 0.78, middle - w * 0.46, h * 0.65, middle - w * 0.36, h * 0.55);
    body.cubicTo(middle - w * 0.38, h * 0.45, middle - w * 0.36, h * 0.3, middle - w * 0.22, h * 0.07);
    QPainterPath tip;
    tip.addRoundedRect(QRectF(middle - w * 0.06, h * 0.95, w * 0.12, h * 0.045), w * 0.06, w * 0.06);
    QRectF const end(middle - w * 0.5, 0, w, h * 0.075); // the eraser
    auto const button = [&](double from, double to) { return QRectF(middle - w * 0.13, h * from, w * 0.26, h * (to - from)); };
    if (XdgPaths::IsSince("Vista")) {
        // Only its outlines
        QPen const line(QColor(110, 110, 110), 1);
        painter.setPen(line);
        painter.setBrush(Qt::white);
        painter.drawPath(tip);
        painter.drawPath(body);
        painter.setPen(QPen(QColor(190, 190, 190), 1));
        painter.save();
        painter.setClipPath(body);
        painter.drawLine(QPointF(0, end.bottom()), QPointF(w, end.bottom()));
        painter.drawLine(QPointF(0, h * 0.55), QPointF(w, h * 0.55));
        painter.drawLine(QPointF(0, h * 0.86), QPointF(w, h * 0.86));
        painter.restore();
        painter.setPen(QPen(QColor(90, 90, 90), 1.4));
        painter.drawRoundedRect(button(0.57, 0.78), w * 0.13, w * 0.13);
        painter.setPen(line);
        painter.drawLine(QPointF(middle - w * 0.13, h * 0.675), QPointF(middle + w * 0.13, h * 0.675));
        return;
    }
    bool const isOld = !XdgPaths::IsSince("XP");
    auto const round = [&](QColor const& color) {
        QLinearGradient gradient(middle - w * 0.45, 0, middle + w * 0.45, 0);
        gradient.setColorAt(0, color.darker(170));
        gradient.setColorAt(0.3, color.lighter(170));
        gradient.setColorAt(0.55, color);
        gradient.setColorAt(1, color.darker(230));
        return gradient;
    };
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(60, 60, 60));
    painter.drawPath(tip);
    painter.setBrush(round(isOld ? QColor(44, 44, 110) : QColor(58, 58, 62)));
    painter.drawPath(body);
    painter.save();
    painter.setClipPath(body);
    painter.fillRect(QRectF(0, h * 0.55, w, h * 0.31), round(isOld ? QColor(128, 116, 108) : QColor(40, 40, 42)));
    painter.fillRect(end, round(isOld ? QColor(150, 150, 150) : QColor(80, 80, 84)));
    painter.restore();
    painter.setPen(QPen(QColor(20, 20, 20), 1));
    painter.setBrush(isOld ? QColor(205, 205, 205) : QColor(92, 92, 98));
    painter.drawRoundedRect(button(0.58, 0.67), 2, 2);
    painter.drawRoundedRect(button(0.68, 0.77), 2, 2);
}

QPixmap TabletPicture(int size)
{
    if (auto const icon = QIcon::fromTheme(QStringLiteral("input-tablet")); XdgPaths::IsSince("Vista") && !icon.isNull())
        return icon.pixmap(size, size);
    QPixmap picture(size, size);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 32.0, size / 32.0);
    painter.setPen(QPen(QColor(30, 30, 30), 1));
    painter.setBrush(QColor(70, 70, 76));
    painter.drawRoundedRect(QRectF(1.5, 6.5, 29, 20), 2, 2);
    painter.setPen(QPen(QColor(150, 150, 156), 1));
    painter.setBrush(QColor(98, 98, 106));
    painter.drawRect(QRectF(8.5, 9.5, 19, 14));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(170, 170, 176));
    for (int i = 0; i < 4; ++i)
        painter.drawRect(QRectF(4, 10 + i * 3.4, 2.5, 2.2));
    // The pen lies across it.
    painter.setPen(QPen(QColor(20, 20, 20), 3.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(28, 4), QPointF(17, 17));
    painter.setPen(QPen(QColor(130, 150, 210), 1.6, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(28, 4), QPointF(18, 16));
    return picture;
}

}
