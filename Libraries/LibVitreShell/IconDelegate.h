// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStyledItemDelegate>

namespace Vitre {

// Files as large icons with a label below, as in Windows.
class IconDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    // Of an item whose icon is pale, and stays so when it is selected.
    static constexpr int PaleRole = 0x1a00;

    // On the desktop, labels have the color of what is behind them.
    IconDelegate(bool onDesktop, QObject* parent);

    // Of the icons on the desktop, since Windows Vista: 32, 48 or 96
    void SetIconSize(int);
    QSize Cell() const { return m_cell; }
    void SetCell(QSize); // at least as large as before
    int IconSize() const { return m_iconSize; }

    // With a shadow, they show the wallpaper instead.
    void SetLabels(QColor const& background, bool shadow)
    {
        m_background = background;
        m_shadow = shadow;
    }

    // Where these are within a cell of a view.
    QRect IconArea(QRect const& cell) const;
    // What is marked since Windows Vista, which also is where the pointer finds the item
    QRect MarkedArea(QRect const& cell, QFontMetrics const&, QString const& text, bool selected) const;
    bool HasMarkedArea() const { return m_isVista; }
    QRect LabelArea(QRect const& cell, QFontMetrics const&, QString const& text, bool selected = false) const;

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return m_cell; }
    void paint(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void updateEditorGeometry(QWidget*, QStyleOptionViewItem const&, QModelIndex const&) const override;

private:
    QStringList Lines(QFontMetrics const&, QString const& text, bool all) const;
    QRect AreaOf(QRect const& cell, QFontMetrics const&, QStringList const& lines) const;
    void PaintLikeVista(QPainter&, QStyleOptionViewItem const&, QModelIndex const&) const;

    bool m_onDesktop;
    // The usual ones of Windows 2000. The desktop of Vista has larger icons.
    QSize m_cell { 75, 75 };
    int m_iconSize { 32 };
    int m_labelTop { 38 };
    int m_top { 0 }; // the space above all of it
    bool m_isVista { false };
    QColor m_background { 0x3a6ea5 };
    bool m_shadow { false };
};

}
