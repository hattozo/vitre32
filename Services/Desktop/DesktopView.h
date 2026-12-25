// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "DesktopModel.h"
#include "Wallpaper.h"

#include <LibVitreShell/IconView.h>
#include <LibVitreShell/Launcher.h>


namespace Vitre {

// The wallpaper with the icons on it.
class DesktopView final : public IconView {
    Q_OBJECT
public:
    DesktopView();
    void ShowIcons(bool); // the wallpaper always stays

protected:
    void paintEvent(QPaintEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Open(QModelIndex const&);
    void MoveSelectionToTrash();
    void EditName(QString const& file);
    void LoadSettings();

    DesktopModel m_model;
    Launcher m_launcher;
    Wallpaper m_wallpaper;
    bool m_singleClick { false }; // is enough to open something
    bool m_iconsHidden { false };
};

}
