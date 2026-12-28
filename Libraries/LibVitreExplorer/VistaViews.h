// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Thumbnails.h>

#include <QListView>
#include <QStyledItemDelegate>
#include <QTreeView>

namespace Vitre {

// Selected and hovered rows and tiles, as the style of Windows Vista has them
void DrawVistaSelection(QPainter&, QRect const&, bool isSelected, bool isHovered, bool isActive);
// In the classic look, only the text is marked. Returns the color for it.
QColor DrawClassicSelection(QPainter&, QRect const& text, bool isSelected, bool isActive);
void DrawClassicMeter(QPainter&, QRect const&, double part); // how full a drive is
QColor VistaViewColor(); // below the files and the panes

class IconCells;

// Files with icons of any size, with pictures of the pictures
class VistaIcons final : public QListView {
    Q_OBJECT
public:
    enum class Size { ExtraLarge, Large, Medium, Small, Tiles };
    explicit VistaIcons(QWidget* parent = nullptr);
    void SetSize(Size);

private:
    IconCells* m_delegate;
};

// One of them, with its name
class IconCells final : public QStyledItemDelegate {
public:
    struct Measures {
        int icon;
        QSize cell;
        bool isBeside; // the name is beside the icon
        int lines;     // of the name
    };
    explicit IconCells(QAbstractItemView&);
    Measures const& Now() const;
    void Set(VistaIcons::Size size) { m_size = size; }
    QRect CheckBoxOf(QRect const& item) const;
    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override;
    void paint(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void updateEditorGeometry(QWidget*, QStyleOptionViewItem const&, QModelIndex const&) const override;

private:
    void PaintIcon(QPainter&, QRect const&, QModelIndex const&) const;

    VistaIcons::Size m_size { VistaIcons::Size::Large };
    mutable Thumbnails m_thumbnails;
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
