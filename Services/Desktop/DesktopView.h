// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "DesktopModel.h"

#include <LibSereneShell/Launcher.h>

#include <QListView>
#include <QPixmap>

namespace Serene {

// The wallpaper with the icons on it. From the settings file:
//
//   [Desktop]
//   Wallpaper=/path/to/picture.png
//   WallpaperMode=Fill      or Stretched, Centered, Tiled
class DesktopView final : public QListView {
    Q_OBJECT
public:
    DesktopView();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Open(QModelIndex const&);
    void MoveSelectionToTrash();
    void Create(QString const& name, bool directory);
    void OpenTerminal();
    void ChooseWallpaper();
    void LoadWallpaper();

    DesktopModel m_model;
    Launcher m_launcher;
    QString m_wallpaperPath;
    QString m_wallpaperMode;
    QPixmap m_original;
    QPixmap m_wallpaper; // fitted to the screen
};

}
