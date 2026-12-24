// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"

#include <LibVitre32Core/XdgPaths.h>

#include <QPainter>
#include <QScreen>

namespace Vitre32 {

// Where the glass is in the picture.
static constexpr QRect s_glass(12, 13, 280, 158);

MonitorPicture::MonitorPicture()
    : m_resolution(screen()->size())
{
    setFixedSize(304, 201);
    if (auto const path = XdgPaths::FindResource("Graphics/Monitor.png"))
        m_frame = QPixmap(QString::fromStdString(path->string()));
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
    painter.setClipRect(s_glass);
    painter.fillRect(s_glass, m_color);
    if (m_wallpaper.isNull())
        return;
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    double const sx = double(s_glass.width()) / m_resolution.width();
    double const sy = double(s_glass.height()) / m_resolution.height();
    if (m_mode == QLatin1String("Stretched")) {
        painter.drawPixmap(s_glass, m_wallpaper);
    } else if (m_mode == QLatin1String("Centered")) {
        QRectF target(0, 0, m_wallpaper.width() * sx, m_wallpaper.height() * sy);
        target.moveCenter(QRectF(s_glass).center());
        painter.drawPixmap(target, m_wallpaper, QRectF(m_wallpaper.rect()));
    } else if (m_mode == QLatin1String("Tiled")) {
        painter.translate(s_glass.topLeft());
        painter.scale(sx, sy);
        painter.drawTiledPixmap(QRect(QPoint(), m_resolution), m_wallpaper);
    } else {
        QRect target(QPoint(), m_wallpaper.size().scaled(s_glass.size(), Qt::KeepAspectRatioByExpanding));
        target.moveCenter(s_glass.center());
        painter.drawPixmap(target, m_wallpaper);
    }
}

}
