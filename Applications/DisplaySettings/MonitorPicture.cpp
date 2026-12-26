// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QPainter>
#include <QScreen>

namespace Vitre {

MonitorPicture::MonitorPicture()
    : m_resolution(screen()->size())
{
    // Where the glass is depends on the picture.
    if (XdgPaths::IsSince("7")) {
        // A flat screen, which nothing on the ISO shows
        m_glass = { 11, 11, 162, 101 };
        m_frame = QPixmap(184, 148);
        m_frame.fill(Qt::transparent);
        QPainter painter(&m_frame);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        QLinearGradient foot(0, 122, 0, 146);
        foot.setColorAt(0, QColor(25, 27, 30));
        foot.setColorAt(1, QColor(92, 96, 102));
        painter.setBrush(foot);
        painter.drawPolygon(QPolygonF({ { 78, 122 }, { 106, 122 }, { 111, 139 }, { 73, 139 } }));
        painter.drawRoundedRect(QRectF(48, 138, 88, 7), 3.5, 3.5);
        QLinearGradient frame(0, 2, 0, 124);
        frame.setColorAt(0, QColor(88, 92, 98));
        frame.setColorAt(0.06, QColor(38, 40, 44));
        frame.setColorAt(1, QColor(16, 17, 19));
        painter.setBrush(frame);
        painter.setPen(QColor(10, 10, 12));
        painter.drawRoundedRect(QRectF(3.5, 3.5, 177, 119), 5, 5);
        painter.setPen(QColor(255, 255, 255, 60));
        painter.drawLine(QPointF(9, 4.5), QPointF(175, 4.5));
    } else if (auto image = ImportedBitmap("Monitor").toImage().convertToFormat(QImage::Format_ARGB32); image.size() == QSize(184, 170) || image.size() == QSize(185, 163)) {
        // That of Windows XP, whose glass is at the same place and shows a desktop
        m_sample = image.width() == 185 ? QPixmap::fromImage(image.copy(16, 17, 152, 112)) : QPixmap();
        // This yellow stands for nothing, and magenta in Windows XP.
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixel(x, y) == (m_sample.isNull() ? 0xffffff00 : 0xffff00ff))
                    image.setPixel(x, y, 0);
            }
        }
        m_frame = QPixmap::fromImage(image);
        m_glass = { 16, 17, 152, 112 };
    } else if (auto const path = XdgPaths::FindResource("Graphics/Monitor.png")) {
        // Not larger than those, or the pages have no room for it
        m_frame = QPixmap(QString::fromStdString(path->string())).scaledToWidth(184, Qt::SmoothTransformation);
        double const scale = m_frame.width() / 304.0;
        m_glass = QRectF(12 * scale, 13 * scale, 280 * scale, 158 * scale).toAlignedRect();
    }
    setFixedSize(m_frame.isNull() ? QSize(184, 170) : m_frame.size());
}

void MonitorPicture::SetWallpaper(QString const& path)
{
    if (path == m_path)
        return;
    m_path = path;
    m_wallpaper = path.isEmpty() ? QPixmap() : QPixmap(path);
    update();
}

void MonitorPicture::SetMode(QString const& mode)
{
    m_mode = mode;
    update();
}

void MonitorPicture::SetColor(QColor const& color)
{
    m_color = color;
    update();
}

void MonitorPicture::SetResolution(QSize size)
{
    if (!size.isEmpty())
        m_resolution = size;
    update();
}

void MonitorPicture::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, m_frame);
    painter.setClipRect(m_glass);
    painter.fillRect(m_glass, m_color);
    if (m_showsSample && !m_sample.isNull()) {
        painter.drawPixmap(m_glass, m_sample);
        return;
    }
    if (m_wallpaper.isNull())
        return;
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    double const sx = double(m_glass.width()) / m_resolution.width();
    double const sy = double(m_glass.height()) / m_resolution.height();
    if (m_mode == QLatin1String("Stretched")) {
        painter.drawPixmap(m_glass, m_wallpaper);
    } else if (m_mode == QLatin1String("Centered")) {
        QRectF target(0, 0, m_wallpaper.width() * sx, m_wallpaper.height() * sy);
        target.moveCenter(QRectF(m_glass).center());
        painter.drawPixmap(target, m_wallpaper, QRectF(m_wallpaper.rect()));
    } else if (m_mode == QLatin1String("Tiled")) {
        painter.translate(m_glass.topLeft());
        painter.scale(sx, sy);
        painter.drawTiledPixmap(QRect(QPoint(), m_resolution), m_wallpaper);
    } else {
        QRect target(QPoint(), m_wallpaper.size().scaled(m_glass.size(), Qt::KeepAspectRatioByExpanding));
        target.moveCenter(m_glass.center());
        painter.drawPixmap(target, m_wallpaper);
    }
}

}
