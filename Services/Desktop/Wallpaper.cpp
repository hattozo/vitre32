// SPDX-License-Identifier: BSD-2-Clause
#include "Wallpaper.h"

#include "DesktopMenu.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>

namespace Vitre {

void Wallpaper::Load()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const path = QString::fromStdString(XdgPaths::Wallpaper());
    if (path != m_path || m_original.isNull())
        m_original = path.isEmpty() ? QPixmap() : QPixmap(path);
    m_path = path;
    m_mode = QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill"));
    m_color = QColor::fromString(QString::fromStdString(settings.Get("Desktop", "Color").value_or("")));
    m_labelShadows = settings.GetBool("Appearance", "IconLabelShadows").value_or(XdgPaths::IsSince("XP"))
        // Windows Vista needs none on a plain color.
        && !(XdgPaths::IsSince("Vista") && m_original.isNull());
    m_fittedTo = {};
}

QColor Wallpaper::Color() const { return m_color.isValid() ? m_color : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Background]); }

void Wallpaper::Paint(QPainter& painter, QRect const& area)
{
    painter.fillRect(area, Color());
    if (m_original.isNull())
        return;
    if (m_mode == QLatin1String("Tiled")) {
        painter.drawTiledPixmap(area, m_original);
        return;
    }
    if (m_fittedTo != area.size()) {
        m_fittedTo = area.size();
        m_fitted = m_mode == QLatin1String("Centered") ? m_original
                                                      : m_original.scaled(area.size(), m_mode == QLatin1String("Stretched") ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatioByExpanding,
                                                            Qt::SmoothTransformation);
    }
    painter.drawPixmap(area.x() + (area.width() - m_fitted.width()) / 2, area.y() + (area.height() - m_fitted.height()) / 2, m_fitted);
}

WallpaperView::WallpaperView()
{
    setWindowTitle(QStringLiteral("Desktop"));
    m_wallpaper.Load();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        m_wallpaper.Load();
        update();
    });
}

void WallpaperView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    m_wallpaper.Paint(painter, rect());
}

void WallpaperView::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    FillDesktopMenu(menu, m_launcher);
    menu.exec(event->globalPos());
}

}
