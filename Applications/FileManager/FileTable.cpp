/*
 * Copyright (c) 2018-2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2022, Glenford Williams <gw_dev@outlook.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2022, networkException <networkexception@serenityos.org>
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The colors and sizes are those of SerenityOS's TableView.
 */
#include "FileTable.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>

namespace Vitre32 {

static constexpr int s_rowPadding = 5;

static QColor Darkened(QColor color, float factor)
{
    return QColor::fromRgbF(color.redF() * factor, color.greenF() * factor, color.blueF() * factor);
}

namespace {

class CellDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        int const width = option.fontMetrics.horizontalAdvance(index.data().toString()) + 2 * FileTable::Padding + (index.column() == 0 ? FileTable::IconWidth : 0);
        return { width, option.fontMetrics.height() + s_rowPadding };
    }

    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        bool const selected = option.state & QStyle::State_Selected;
        auto area = option.rect;
        if (index.column() == 0) {
            auto pixmap = index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(16, 16), painter->device()->devicePixelRatio(), selected ? QIcon::Selected : QIcon::Normal);
            if (!selected && option.state & QStyle::State_MouseOver)
                pixmap = Brightened(pixmap);
            auto const size = pixmap.deviceIndependentSize().toSize();
            painter->drawPixmap(area.x() + FileTable::Padding + (16 - size.width()) / 2, area.y() + (area.height() - size.height()) / 2, pixmap);
            area.setLeft(area.left() + FileTable::IconWidth);
        }
        area.adjust(FileTable::Padding, 0, -FileTable::Padding, 0);
        painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
        auto const alignment = Qt::Alignment(index.data(Qt::TextAlignmentRole).toInt());
        painter->drawText(area, int(alignment ? alignment : Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine,
            option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, area.width()));
    }

    void updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const override
    {
        editor->setGeometry(option.rect.adjusted(FileTable::IconWidth, 0, 0, 0));
    }
};

}

FileTable::FileTable(QWidget* parent)
    : QTreeView(parent)
{
    setItemDelegate(new CellDelegate(this));
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setUniformRowHeights(true);
    setIndentation(0);
    setIconSize({ 16, 16 });
    setAllColumnsShowFocus(true);
    header()->setStretchLastSection(false);
}

void FileTable::FitColumns()
{
    for (int column = 0; column < header()->count(); ++column)
        resizeColumnToContents(column);
}

void FileTable::drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const selected = selectionModel()->isSelected(index);
    auto const base = ToQColor(theme[ColorRole::Base]);
    bool const odd = index.row() % 2;
    auto row = option.rect;
    row.setWidth(std::max(row.width(), viewport()->width()));
    painter->fillRect(row, selected ? palette().color(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight) : odd ? Darkened(base, 0.8f) : base);
    if (!selected) {
        QRect const name(columnViewportPosition(0) + IconWidth, row.y(), columnWidth(0) - IconWidth, row.height());
        painter->fillRect(name, Darkened(base, odd ? 0.7f : 0.9f));
    }
    auto cells = option;
    cells.palette.setColor(QPalette::Highlight, Qt::transparent); // painted already
    QTreeView::drawRow(painter, cells, index);
}

void FileTable::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        auto const point = event->position().toPoint();
        auto const index = indexAt(point);
        bool onName = false;
        if (index.isValid() && index.column() == 0) {
            auto const width = IconWidth + 2 * Padding + fontMetrics().horizontalAdvance(index.data(Qt::DisplayRole).toString());
            onName = point.x() < visualRect(index).left() + width;
        }
        setDragEnabled(onName);
    }
    QTreeView::mousePressEvent(event);
}

void FileTable::mouseReleaseEvent(QMouseEvent* event)
{
    QTreeView::mouseReleaseEvent(event);
    setDragEnabled(true);
}

}
