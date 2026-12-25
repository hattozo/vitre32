/*
 * Copyright (c) 2018-2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2022, Glenford Williams <gw_dev@outlook.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2022, networkException <networkexception@serenityos.org>
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The colors and sizes are those of SerenityOS's TableView.
 */
#include "FileTable.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreShell/FileModel.h>

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>

#include <array>

namespace Vitre {

static constexpr int s_rowPadding = 5;

namespace {

class CellDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        int const width = option.fontMetrics.horizontalAdvance(index.data().toString()) + 2 * FileTable::Padding + (index.column() == 0 ? FileTable::IconWidth : 0);
        return { width, option.fontMetrics.height() + (HasVistaExplorer() ? 2 : s_rowPadding) };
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
    , m_isVista(HasVistaExplorer())
{
    setItemDelegate(new CellDelegate(this));
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setUniformRowHeights(true);
    setIndentation(0);
    setIconSize({ 16, 16 });
    setAllColumnsShowFocus(true);
    header()->setStretchLastSection(false);
    if (m_isVista) {
        setMouseTracking(true);
        // Windows Vista has the date before the size.
        header()->setFirstSectionMovable(false);
    }
}

void FileTable::FitColumns()
{
    for (int column = 0; column < header()->count(); ++column)
        resizeColumnToContents(column);
    if (!m_isVista)
        return;
    // As wide as in the original at least
    static constexpr std::array widths { 160, 80, 120, 120 };
    for (int column = 0; column < std::min(header()->count(), int(widths.size())); ++column)
        header()->resizeSection(column, std::max(widths[std::size_t(column)], header()->sectionSize(column)));
    if (header()->visualIndex(FileModel::Modified) != 1) {
        header()->moveSection(header()->visualIndex(FileModel::Modified), 1);
        header()->moveSection(header()->visualIndex(FileModel::Type), 2);
    }
}

void FileTable::drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const selected = selectionModel()->isSelected(index);
    if (m_isVista) {
        painter->fillRect(option.rect, palette().base());
        // Light lines between the columns, and the light over all of them
        for (int column = 0, x = -horizontalOffset(); column < header()->count(); ++column) {
            x += header()->sectionSize(header()->logicalIndex(column));
            painter->fillRect(x - 1, option.rect.y(), 1, option.rect.height(), QColor(237, 237, 237));
        }
        bool const isHovered = underMouse() && indexAt(viewport()->mapFromGlobal(QCursor::pos())).row() == index.row();
        DrawVistaSelection(*painter, QRect(1 - horizontalOffset(), option.rect.y(), header()->length() - 2, option.rect.height()), selected, isHovered, hasFocus());
        auto cells = option;
        cells.palette.setColor(QPalette::Highlight, Qt::transparent);
        cells.palette.setColor(QPalette::HighlightedText, Qt::black);
        cells.state &= ~QStyle::State_MouseOver;
        QTreeView::drawRow(painter, cells, index);
        return;
    }
    auto const base = ToQColor(theme[ColorRole::Window]);
    // Only the name shows that a file is selected.
    painter->fillRect(option.rect, base);
    if (selected) {
        auto const width = std::min(fontMetrics().horizontalAdvance(index.siblingAtColumn(0).data().toString()) + 6, columnWidth(0) - IconWidth);
        painter->fillRect(QRect(columnViewportPosition(0) + IconWidth, option.rect.y(), width, option.rect.height()),
            palette().color(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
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
