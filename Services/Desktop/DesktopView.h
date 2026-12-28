// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "DesktopModel.h"
#include "Wallpaper.h"

#include <LibVitreShell/IconView.h>
#include <LibVitreShell/Launcher.h>

#include <QHash>
#include <QSet>

class QMenu;

namespace Vitre {

// The wallpaper with the icons on it.
class DesktopView final : public IconView {
    Q_OBJECT
public:
    DesktopView();
    void ShowIcons(bool); // the wallpaper always stays

protected:
    QModelIndex indexAt(QPoint const&) const override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void startDrag(Qt::DropActions) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void doItemsLayout() override;

private:
    void Open(QModelIndex const&);
    void MoveSelectionToTrash();
    void Remove(QList<QPersistentModelIndex> const&);
    void MakeShortcutTo(QModelIndex const&);
    void EditName(QString const& file);
    void LoadSettings();
    void SetIconSize(int);
    enum class Order { Name, Size, Type, Date };
    void AddArrangements(QMenu&);
    void Arrange(Order);
    // Icons lie in a grid. Those that the user has moved stay where they are, and all
    // others fill the free cells from the top left.
    void PlaceIcons();
    void MoveIcons(QPoint const& by);
    void SavePlaces() const;
    void StretchGrid();
    QPoint CornerOf(QPoint cell) const;
    QSize m_least; // of a cell
    QSize CellsOnScreen() const;
    QPoint CellNear(QPoint wanted, QSet<QPoint> const& taken) const;
    bool IsOwnDrag(QDropEvent const&) const;

    DesktopModel m_model;
    Launcher m_launcher;
    Wallpaper m_wallpaper;
    bool m_singleClick { false }; // is enough to open something
    bool m_iconsHidden { false }; // at the end of a session
    bool m_iconsOff { false };    // as the user wants it
    bool AreIconsOff() const; // also by a policy
    bool m_autoArrange { false };
    int m_iconSize { 48 }; // since Windows Vista
    QHash<QString, QPoint> m_places; // column and row, by the model's key
    QPoint m_pressedAt;
};

}
