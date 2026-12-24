// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStyledItemDelegate>

namespace Vitre {

// Files as large icons with a label below, as in Windows.
class IconDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    static constexpr int CellSize = 75; // of Windows 2000
    static constexpr int IconSize = 32;
    // Of an item whose icon is pale, and stays so when it is selected.
    static constexpr int PaleRole = 0x1a00;

    // On the desktop, labels have the color of what is behind them.
    IconDelegate(bool onDesktop, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_onDesktop(onDesktop)
    {
    }

    // With a shadow, they show the wallpaper instead.
    void SetLabels(QColor const& background, bool shadow)
    {
        m_background = background;
        m_shadow = shadow;
    }

    // Where these are within a cell of a view.
    static QRect IconArea(QRect const& cell);
    static QRect LabelArea(QRect const& cell, QFontMetrics const&, QString const& text);

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { CellSize, CellSize }; }
    void paint(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void updateEditorGeometry(QWidget*, QStyleOptionViewItem const&, QModelIndex const&) const override;

private:
    bool m_onDesktop;
    QColor m_background { 0x3a6ea5 };
    bool m_shadow { false };
};

}
