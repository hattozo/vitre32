// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStyledItemDelegate>

namespace Vitre32 {

// Files as large icons with a label below, as on SerenityOS.
class IconDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    static constexpr int CellSize = 80;
    static constexpr int IconSize = 32;

    // On the desktop, labels are white with a shadow.
    IconDelegate(bool onDesktop, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_onDesktop(onDesktop)
    {
    }

    // Where these are within a cell of a view.
    static QRect IconArea(QRect const& cell);
    static QRect LabelArea(QRect const& cell, QFontMetrics const&, QString const& text);

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { CellSize, CellSize }; }
    void paint(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void updateEditorGeometry(QWidget*, QStyleOptionViewItem const&, QModelIndex const&) const override;

private:
    bool m_onDesktop;
};

}
