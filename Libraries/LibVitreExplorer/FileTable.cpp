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

#include "CheckBoxes.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileModel.h>

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <LibVitreCore/ConfigFile.h>

#include <QApplication>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOptionRubberBand>
#include <QStyledItemDelegate>

#include <algorithm>
#include <array>
#include <utility>

namespace Vitre {

static constexpr int s_rowPadding = 5;

namespace {

class CellDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        int const width = option.fontMetrics.horizontalAdvance(index.data().toString()) + 2 * FileTable::Padding + (index.column() == 0 ? FileTable::IconWidth + (CheckBoxes::AreOn() ? CheckBoxes::Space : 0) : 0);
        return { width, XdgPaths::IsSince("7") && HasVistaExplorer() ? 21 : option.fontMetrics.height() + (HasVistaExplorer() ? 2 : s_rowPadding) };
    }

    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        bool const selected = option.state & QStyle::State_Selected;
        auto area = option.rect;
        if (index.column() == 0) {
            if (CheckBoxes::AreOn()) {
                if (selected || CheckBoxes::IsPointerIn(option, area))
                    CheckBoxes::Paint(*painter, { area.x() + FileTable::Padding + 1, area.y() + (area.height() - CheckBoxes::Size) / 2, CheckBoxes::Size, CheckBoxes::Size }, option, selected);
                area.setLeft(area.left() + CheckBoxes::Space);
            }
            auto pixmap = index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(16, 16), painter->device()->devicePixelRatio(), selected ? QIcon::Selected : QIcon::Normal);
            if (!selected && option.state & QStyle::State_MouseOver)
                pixmap = Brightened(pixmap);
            auto const size = pixmap.deviceIndependentSize().toSize();
            painter->drawPixmap(area.x() + FileTable::Padding + (16 - size.width()) / 2, area.y() + (area.height() - size.height()) / 2, pixmap);
            area.setLeft(area.left() + FileTable::IconWidth);
        }
        bool const isRoomy = index.column() != 0 && XdgPaths::IsSince("7") && HasVistaExplorer() && !IsClassicExplorer();
        area.adjust(isRoomy ? 5 : FileTable::Padding, 0, isRoomy ? -7 : -FileTable::Padding, 0);
        // Only the name is black there.
        if (index.column() != 0 && XdgPaths::IsSince("7") && HasVistaExplorer() && !IsClassicExplorer())
            painter->setPen(QColor(109, 109, 109));
        else
            painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
        auto const alignment = Qt::Alignment(index.data(Qt::TextAlignmentRole).toInt());
        painter->drawText(area, int(alignment ? alignment : Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine,
            option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, area.width()));
    }

    void updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const override
    {
        editor->setGeometry(option.rect.adjusted(FileTable::IconWidth + (CheckBoxes::AreOn() ? CheckBoxes::Space : 0), 0, 0, 0));
    }
};

}

static std::filesystem::path ColumnsFile() { return XdgPaths::SettingsFile().parent_path() / "Folders.ini"; }

QStyledItemDelegate* FileTable::MakeCells(QObject* parent) { return new CellDelegate(parent); }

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
    setAllColumnsShowFocus(!m_isVista || IsClassicExplorer());
    header()->setStretchLastSection(false);
    m_saveColumns.setSingleShot(true);
    m_saveColumns.setInterval(500);
    connect(header(), &QHeaderView::sectionResized, this, [this] {
        if (!m_isFitting && header()->underMouse())
            m_saveColumns.start();
    });
    connect(header(), &QHeaderView::sectionMoved, this, [this] {
        if (!m_isFitting)
            m_saveColumns.start();
    });
    connect(&m_saveColumns, &QTimer::timeout, this, [this] {
        QStringList widths;
        for (int column = 0; column < header()->count(); ++column)
            widths << QString::number(header()->sectionSize(column));
        auto file = ConfigFile::Load(ColumnsFile()).value_or(ConfigFile {});
        file.Set("Columns", XdgPaths::Edition(), widths.join(QLatin1Char(',')).toStdString());
        QStringList order;
        for (int place = 0; place < header()->count(); ++place)
            order << QString::number(header()->logicalIndex(place));
        file.Set("ColumnOrder", XdgPaths::Edition(), order.join(QLatin1Char(',')).toStdString());
        file.Save(ColumnsFile());
    });
    CheckBoxes::Add(*this);
    if (m_isVista) {
        setMouseTracking(true);
        // Windows Vista has the date before the size.
        header()->setFirstSectionMovable(true); // also the names may stand elsewhere, as tried in 7
        if (XdgPaths::IsSince("7") && !IsClassicExplorer())
            header()->setFixedHeight(31);
        m_scroll.setInterval(40);
        connect(&m_scroll, &QTimer::timeout, this, [this] {
            auto const at = viewport()->mapFromGlobal(QCursor::pos());
            int const step = at.y() < 0 ? -1 : at.y() >= viewport()->height() ? 1 : 0;
            verticalScrollBar()->setValue(verticalScrollBar()->value() + step);
            DragBand(at);
        });
    }
}

void FileTable::FitColumns()
{
    m_isFitting = true;
    auto const order = QString::fromStdString(ConfigFile::Load(ColumnsFile()).value_or(ConfigFile {}).Get("ColumnOrder", XdgPaths::Edition()).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    // What the user has chosen counts everywhere.
    auto const own = QString::fromStdString(ConfigFile::Load(ColumnsFile()).value_or(ConfigFile {}).Get("Columns", XdgPaths::Edition()).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (own.size() == header()->count()) {
        for (int column = 0; column < header()->count(); ++column)
            header()->resizeSection(column, std::clamp(own[column].toInt(), 20, 4000));
    } else if (m_isVista) {
        // As wide as in the original, however long the names are
        std::array const widths { XdgPaths::IsSince("7") ? 260 : 160, 80, 120, 120 };
        for (int column = 0; column < std::min(header()->count(), int(widths.size())); ++column)
            header()->resizeSection(column, widths[std::size_t(column)]);
    } else {
        for (int column = 0; column < header()->count(); ++column) {
            resizeColumnToContents(column);
            header()->resizeSection(column, std::min(header()->sectionSize(column), 400)); // one long name is not worth more
        }
    }
    // Where the user has dragged them, or as the original has them
    QList<int> places;
    for (auto const& column : order) {
        if (int const number = column.toInt(); number >= 0 && number < header()->count() && !places.contains(number))
            places << number;
    }
    if (places.isEmpty() && m_isVista)
        places = { FileModel::Name, FileModel::Modified, FileModel::Type };
    for (int place = 0; place < places.size() && places[place] < header()->count(); ++place) {
        if (int const now = header()->visualIndex(places[place]); now != place)
            header()->moveSection(now, place);
    }
    m_isFitting = false;
}

void FileTable::drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const selected = selectionModel()->isSelected(index);
    if (m_isVista) {
        painter->fillRect(option.rect, palette().base());
        if (IsClassicExplorer()) {
            // The whole row
            if (selected)
                painter->fillRect(QRect(-horizontalOffset(), option.rect.y(), header()->length(), option.rect.height()), palette().color(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
            auto cells = option;
            cells.palette.setColor(QPalette::Highlight, Qt::transparent);
            cells.palette.setColor(QPalette::HighlightedText, ToQColor(theme[hasFocus() ? ColorRole::HilightText : ColorRole::WindowText]));
            QTreeView::drawRow(painter, cells, index);
            return;
        }
        // Light lines between the columns, and the light over all of them
        for (int column = 0, x = -horizontalOffset(); column < header()->count() && !XdgPaths::IsSince("7"); ++column) {
            x += header()->sectionSize(header()->logicalIndex(column));
            painter->fillRect(x - 1, option.rect.y(), 1, option.rect.height(), QColor(237, 237, 237));
        }
        bool const isHovered = underMouse() && indexAt(viewport()->mapFromGlobal(QCursor::pos())).row() == index.row();
        int const edge = XdgPaths::IsSince("7") ? 3 : 1;
        DrawVistaSelection(*painter, QRect(edge - horizontalOffset(), option.rect.y(), header()->length() - 2 * edge, option.rect.height()), selected, isHovered, hasFocus());
        // Where the keyboard is, once the user has done anything here
        if (!selected && m_isTouched && hasFocus() && currentIndex().row() == index.row()) {
            painter->setPen(QColor(125, 162, 206));
            painter->setRenderHint(QPainter::Antialiasing);
            painter->drawRoundedRect(QRectF(edge + 0.5 - horizontalOffset(), option.rect.y() + 0.5, header()->length() - 2 * edge - 1, option.rect.height() - 1), 2, 2);
            painter->setRenderHint(QPainter::Antialiasing, false);
        }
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

void FileTable::setRootIndex(QModelIndex const& index)
{
    m_isTouched = false;
    QTreeView::setRootIndex(index);
}

void FileTable::keyPressEvent(QKeyEvent* event)
{
    m_isTouched = true;
    QTreeView::keyPressEvent(event);
}

void FileTable::mousePressEvent(QMouseEvent* event)
{
    m_isTouched = true;
    if (event->button() == Qt::LeftButton) {
        auto const point = event->position().toPoint();
        auto const index = indexAt(point);
        bool onName = false;
        if (index.isValid() && index.column() == 0) {
            auto const width = (CheckBoxes::AreOn() ? CheckBoxes::Space : 0) + IconWidth + 2 * Padding + fontMetrics().horizontalAdvance(index.data(Qt::DisplayRole).toString());
            onName = point.x() < visualRect(index).left() + width;
        }
        setDragEnabled(onName);
        if (m_isVista && !onName) {
            bool const adds = event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
            m_band = Band { point + Offset(), point + Offset(), false, adds ? selectionModel()->selection() : QItemSelection() };
        }
    }
    QTreeView::mousePressEvent(event);
}

void FileTable::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_band || !(event->buttons() & Qt::LeftButton)) {
        QTreeView::mouseMoveEvent(event);
        return;
    }
    auto const at = event->position().toPoint();
    if (!m_band->isVisible && (at + Offset() - m_band->from).manhattanLength() < QApplication::startDragDistance())
        return;
    m_band->isVisible = true;
    if (viewport()->rect().contains(at))
        m_scroll.stop();
    else if (!m_scroll.isActive())
        m_scroll.start();
    DragBand(at);
}

void FileTable::DragBand(QPoint at)
{
    if (!m_band)
        return;
    m_band->to = at + Offset();
    QRect const band = QRect(m_band->from, m_band->to).normalized();
    auto selection = m_band->before;
    int const count = model() ? model()->rowCount(rootIndex()) : 0;
    int const height = count ? rowHeight(model()->index(0, 0, rootIndex())) : 0;
    if (height > 0 && band.left() < header()->length() && band.right() >= 0) {
        int const first = std::max(0, band.top() / height);
        int const last = band.bottom() < 0 ? -1 : std::min(count - 1, band.bottom() / height);
        if (first <= last)
            selection.merge({ model()->index(first, 0, rootIndex()), model()->index(last, 0, rootIndex()) }, QItemSelectionModel::Select);
    }
    selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    viewport()->update();
}

void FileTable::EndBand()
{
    m_scroll.stop();
    if (std::exchange(m_band, std::nullopt))
        viewport()->update();
}

void FileTable::paintEvent(QPaintEvent* event)
{
    QTreeView::paintEvent(event);
    if (!m_band || !m_band->isVisible)
        return;
    QPainter painter(viewport());
    QStyleOptionRubberBand option;
    option.initFrom(viewport());
    option.rect = QRect(m_band->from, m_band->to).normalized().translated(-Offset());
    option.shape = QRubberBand::Rectangle;
    style()->drawControl(QStyle::CE_RubberBand, &option, &painter, viewport());
}

void FileTable::mouseReleaseEvent(QMouseEvent* event)
{
    EndBand();
    QTreeView::mouseReleaseEvent(event);
    setDragEnabled(true);
}

}
