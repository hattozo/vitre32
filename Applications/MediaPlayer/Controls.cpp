// SPDX-License-Identifier: BSD-2-Clause
#include "Controls.h"

#include <LibVitreShell/Banner.h>

#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionSlider>

namespace Vitre {

// One picture of a strip, whose first pixel is the color that is not drawn.
static QPixmap Cut(char const* strip, QSize cell, int column, int row = 0)
{
    auto const all = ImportedBitmap(strip);
    if (all.isNull())
        return {};
    auto image = all.copy(QRect(QPoint(column * cell.width(), row * cell.height()), cell)).toImage().convertToFormat(QImage::Format_ARGB32);
    auto const key = all.toImage().pixel(0, 0);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) == key)
                image.setPixel(x, y, 0);
        }
    }
    return QPixmap::fromImage(image);
}

static QPixmap Drawn(MediaPicture picture, QColor const& color)
{
    QPixmap pixmap(20, 20);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    auto const triangle = [&](int x, int width, bool right) {
        int const tip = right ? x + width : x;
        int const base = right ? x : x + width;
        painter.drawPolygon(QPolygon({ { base, 10 - width }, { tip, 10 }, { base, 10 + width } }));
    };
    switch (picture) {
    case MediaPicture::Play:
        painter.drawPolygon(QPolygon({ { 6, 4 }, { 15, 10 }, { 6, 16 } }));
        break;
    case MediaPicture::Pause:
        painter.drawRect(6, 5, 3, 10);
        painter.drawRect(11, 5, 3, 10);
        break;
    case MediaPicture::Stop:
        painter.drawRect(6, 6, 8, 8);
        break;
    case MediaPicture::SkipBack:
        painter.drawRect(4, 6, 2, 8);
        [[fallthrough]];
    case MediaPicture::Rewind:
        triangle(6, 4, false);
        triangle(11, 4, false);
        break;
    case MediaPicture::SkipForward:
        painter.drawRect(14, 6, 2, 8);
        [[fallthrough]];
    case MediaPicture::FastForward:
        triangle(5, 4, true);
        triangle(10, 4, true);
        break;
    case MediaPicture::Preview:
        for (int y = 5; y < 16; y += 4) {
            painter.drawRect(6, y, 2, 2);
            painter.drawRect(11, y, 4, 2);
        }
        break;
    }
    return pixmap;
}

QIcon IconOf(MediaPicture picture)
{
    static constexpr QSize cell(20, 20);
    auto const normal = Cut("MediaButtons", cell, int(picture));
    QIcon icon(normal.isNull() ? Drawn(picture, Qt::black) : normal);
    auto const disabled = Cut("MediaButtonsDisabled", cell, int(picture));
    icon.addPixmap(disabled.isNull() ? Drawn(picture, QColor(0x808080)) : disabled, QIcon::Disabled);
    return icon;
}

QIcon VolumeIcon(bool muted)
{
    auto const picture = Cut("MediaVolume", { 20, 20 }, muted ? 1 : 0);
    return picture.isNull() ? QIcon::fromTheme(muted ? QStringLiteral("audio-volume-muted") : QStringLiteral("audio-volume-medium")) : QIcon(picture);
}

QIcon IconOf(PagePicture picture)
{
    static constexpr QSize cell(24, 22);
    auto const normal = Cut("MediaPages", cell, int(picture), 1);
    if (normal.isNull()) {
        static char const* const names[] = { "go-previous", "go-next", "video-x-generic", "audio-x-generic", "applications-internet", "system-search", "video-x-generic" };
        return QIcon::fromTheme(QLatin1String(names[int(picture)]));
    }
    QIcon icon(normal);
    icon.addPixmap(Cut("MediaPages", cell, int(picture), 0), QIcon::Disabled);
    icon.addPixmap(Cut("MediaPages", cell, int(picture), 2), QIcon::Active);
    return icon;
}

static void DrawRaised(QPainter& painter, QRect const& rect, QPalette const& palette)
{
    painter.fillRect(rect, palette.button());
    painter.setPen(palette.color(QPalette::Light));
    painter.drawLine(rect.topLeft(), rect.topRight());
    painter.drawLine(rect.topLeft(), rect.bottomLeft());
    painter.setPen(palette.color(QPalette::Dark));
    painter.drawLine(rect.right() - 1, rect.top() + 1, rect.right() - 1, rect.bottom() - 1);
    painter.drawLine(rect.left() + 1, rect.bottom() - 1, rect.right() - 1, rect.bottom() - 1);
    painter.setPen(palette.color(QPalette::Shadow));
    painter.drawLine(rect.topRight(), rect.bottomRight());
    painter.drawLine(rect.bottomLeft(), rect.bottomRight());
}

static int ThumbPosition(QSlider const& slider, int length)
{
    return QStyle::sliderPositionFromValue(slider.minimum(), slider.maximum(), slider.sliderPosition(), slider.width() - length, slider.layoutDirection() == Qt::RightToLeft);
}

SeekBar::SeekBar(QWidget* parent)
    : JumpSlider(parent)
{
    setFixedHeight(16);
}

void SeekBar::paintEvent(QPaintEvent*)
{
    static constexpr int length = 13;
    QPainter painter(this);
    QRect const groove(2, 5, width() - 4, 7);
    painter.setPen(palette().color(QPalette::Dark));
    painter.drawLine(groove.topLeft(), groove.topRight());
    painter.drawLine(groove.topLeft(), groove.bottomLeft());
    painter.setPen(palette().color(QPalette::Light));
    painter.drawLine(groove.bottomLeft(), groove.bottomRight());
    painter.drawLine(groove.topRight(), groove.bottomRight());
    QRect const thumb(ThumbPosition(*this, length), 1, length, 14);
    DrawRaised(painter, thumb, palette());
    // The mark in its middle
    painter.setPen(palette().color(isEnabled() ? QPalette::Shadow : QPalette::Dark));
    painter.drawLine(thumb.x() + 4, 5, thumb.x() + 4, 10);
    painter.drawLine(thumb.x() + 4, 5, thumb.x() + 7, 5);
    painter.drawLine(thumb.x() + 4, 10, thumb.x() + 7, 10);
    if (hasFocus()) {
        painter.setPen(QPen(palette().color(QPalette::Shadow), 1, Qt::DotLine));
        painter.drawRect(thumb.adjusted(2, 2, -3, -3));
    }
}

VolumeWedge::VolumeWedge(QWidget* parent)
    : JumpSlider(parent)
{
    setFixedSize(50, 20);
}

void VolumeWedge::paintEvent(QPaintEvent*)
{
    static constexpr int length = 10;
    QPainter painter(this);
    int const bottom = height() - 3;
    painter.setPen(palette().color(QPalette::Dark));
    painter.drawLine(0, bottom, width() - 1, 3);
    painter.setPen(palette().color(QPalette::Light));
    painter.drawLine(0, bottom, width() - 1, bottom);
    painter.drawLine(width() - 1, 3, width() - 1, bottom);
    DrawRaised(painter, QRect(ThumbPosition(*this, length), 0, length, height()), palette());
}

}
