// SPDX-License-Identifier: BSD-2-Clause
#include "IconView.h"

#include "IconDelegate.h"

namespace Vitre32 {

IconView::IconView(bool onDesktop, QWidget* parent)
    : QListView(parent)
{
    setItemDelegate(new IconDelegate(onDesktop, this));
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setGridSize({ IconDelegate::CellSize, IconDelegate::CellSize });
    setIconSize({ IconDelegate::IconSize, IconDelegate::IconSize });
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionRectVisible(true);
}

bool IconView::Touches(QModelIndex const& index, QRect const& area) const
{
    auto const cell = visualRect(index);
    if (!cell.intersects(area))
        return false;
    return IconDelegate::IconArea(cell).intersects(area)
        || IconDelegate::LabelArea(cell, fontMetrics(), index.data(Qt::DisplayRole).toString()).intersects(area);
}

QModelIndex IconView::indexAt(QPoint const& point) const
{
    auto const index = QListView::indexAt(point);
    return index.isValid() && Touches(index, QRect(point, QSize(1, 1))) ? index : QModelIndex();
}

void IconView::setSelection(QRect const& area, QItemSelectionModel::SelectionFlags flags)
{
    if (state() != QAbstractItemView::DragSelectingState) {
        QListView::setSelection(area, flags);
        return;
    }
    QItemSelection selection;
    auto const marked = area.normalized();
    for (int row = 0; row < model()->rowCount(rootIndex()); ++row) {
        if (auto const index = model()->index(row, modelColumn(), rootIndex()); Touches(index, marked))
            selection.select(index, index);
    }
    selectionModel()->select(selection, flags);
}

}
