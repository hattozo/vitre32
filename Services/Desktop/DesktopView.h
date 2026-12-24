// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "DesktopModel.h"
#include "Wallpaper.h"

#include <LibVitre32Shell/IconView.h>
#include <LibVitre32Shell/Launcher.h>


namespace Vitre32 {

// The wallpaper with the icons on it.
class DesktopView final : public IconView {
    Q_OBJECT
public:
    DesktopView();

protected:
    void paintEvent(QPaintEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Open(QModelIndex const&);
    void MoveSelectionToTrash();
    void EditName(QString const& file);
    void LoadWallpaper();

    DesktopModel m_model;
    Launcher m_launcher;
    Wallpaper m_wallpaper;
};

}
