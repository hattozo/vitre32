// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Shell/Launcher.h>

#include <QColor>
#include <QPixmap>
#include <QWidget>

class QPainter;

namespace Vitre32 {

// The background of the desktop. From the settings file:
//
//   [Desktop]
//   Wallpaper=/path/to/picture.png
//   WallpaperMode=Fill      or Stretched, Centered, Tiled
//   Color=#505050           instead of the theme's
class Wallpaper {
public:
    // Reads the settings again.
    void Load();
    void Paint(QPainter&, QRect const& area);
    QString const& Path() const { return m_path; }

private:
    QString m_path;
    QString m_mode;
    QColor m_color;
    QPixmap m_original;
    QPixmap m_fitted;
    QSize m_fittedTo;
};

// Only the background with its menu, for the screens without icons.
class WallpaperView final : public QWidget {
    Q_OBJECT
public:
    WallpaperView();

protected:
    void paintEvent(QPaintEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    Wallpaper m_wallpaper;
    Launcher m_launcher;
};

}
