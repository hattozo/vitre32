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
    if (auto image = ImportedBitmap("Monitor").toImage().convertToFormat(QImage::Format_ARGB32); image.size() == QSize(184, 170)) {
        // This yellow stands for nothing.
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixel(x, y) == 0xffffff00)
                    image.setPixel(x, y, 0);
            }
        }
        m_frame = QPixmap::fromImage(image);
        m_glass = { 16, 17, 152, 112 };
    } else if (auto const path = XdgPaths::FindResource("Graphics/Monitor.png")) {
        m_frame = QPixmap(QString::fromStdString(path->string()));
        m_glass = { 12, 13, 280, 158 };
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
