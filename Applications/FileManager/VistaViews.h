// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Thumbnails.h>

#include <QListView>
#include <QStyledItemDelegate>
#include <QTreeView>

namespace Vitre {

// Selected and hovered rows and tiles, as the style of Windows Vista has them
void DrawVistaSelection(QPainter&, QRect const&, bool isSelected, bool isHovered, bool isActive);

// Files with icons of any size, with pictures of the pictures
class VistaIcons final : public QListView {
    Q_OBJECT
public:
    enum class Size { ExtraLarge, Large, Medium, Small, Tiles };
    explicit VistaIcons(QWidget* parent = nullptr);
    void SetSize(Size);

private:
    class Delegate;
    Delegate* m_delegate;
};

// The tree of the folders: without lines, and with arrows that only show while the
// pointer is there
class VistaTree final : public QTreeView {
    Q_OBJECT
public:
    explicit VistaTree(QWidget* parent = nullptr);

protected:
    void drawRow(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    int DepthOf(QModelIndex const&) const;
    QRect ArrowOf(QModelIndex const&) const;
    bool Toggle(QPoint);
    QPersistentModelIndex m_hovered;
    bool m_isOver { false };
};


}
