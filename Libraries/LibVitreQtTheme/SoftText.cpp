// SPDX-License-Identifier: BSD-2-Clause
#include "SoftText.h"

#include <QFontMetrics>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace Vitre {

QFont SoftFont(QString const& family, int pixels, bool italic)
{
    QFont font(family);
    font.setPixelSize(pixels);
    font.setItalic(italic);
    font.setStyleStrategy(QFont::PreferAntialias);
    font.setHintingPreference(QFont::PreferFullHinting);
    return font;
}

void DrawSoftText(QPainter& painter, QPoint at, QString const& text, QFont const& font, QColor const& color, QColor const& shadow)
{
    // Matched with a picture of the start button of Windows XP
    static constexpr int s_reach = 2;
    static constexpr double s_strength = 1.4;
    static constexpr int s_room = 6;
    QFontMetrics const metrics(font);
    qreal const scale = painter.device()->devicePixelRatio();
    QSize const size((QSizeF(metrics.horizontalAdvance(text) + 2 * s_room, metrics.height() + 2 * s_room) * scale).toSize());
    if (text.isEmpty() || size.isEmpty())
        return;
    QImage letters(size, QImage::Format_ARGB32_Premultiplied);
    letters.setDevicePixelRatio(scale);
    letters.fill(Qt::transparent);
    QPainter first(&letters);
    first.setFont(font);
    first.setPen(Qt::white);
    first.drawText(s_room, s_room + metrics.ascent(), text);
    first.end();

    QImage soft(size, QImage::Format_ARGB32_Premultiplied);
    soft.setDevicePixelRatio(scale);
    int const offset = std::max(1, qRound(scale));
    for (int y = 0; y < size.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(soft.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            double sum = 0;
            double all = 0;
            for (int dy = -s_reach; dy <= s_reach; ++dy) {
                for (int dx = -s_reach; dx <= s_reach; ++dx) {
                    double const weight = 1.0 / (1 + dx * dx + dy * dy);
                    all += weight;
                    int const fromX = x + (dx - 1) * offset;
                    int const fromY = y + (dy - 1) * offset;
                    if (fromX >= 0 && fromY >= 0 && fromX < size.width() && fromY < size.height())
                        sum += weight * qAlpha(reinterpret_cast<QRgb const*>(letters.constScanLine(fromY))[fromX]);
                }
            }
            int const alpha = int(std::min(255.0, sum / all * s_strength));
            row[x] = qPremultiply(qRgba(shadow.red(), shadow.green(), shadow.blue(), alpha));
        }
    }
    painter.drawImage(at - QPoint(s_room, s_room + metrics.ascent()), soft);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(at, text);
}

}
