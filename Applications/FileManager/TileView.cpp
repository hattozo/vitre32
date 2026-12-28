// SPDX-License-Identifier: BSD-2-Clause
#include "TileView.h"

#include "ShellStyle.h"
#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/Skin.h>

#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOptionRubberBand>

namespace Vitre {

// Measured from Windows XP
static constexpr int s_icon = 48;

TileView::TileView(Look look, QWidget* parent)
    : QListView(parent)
    , m_look(look)
{
    setIconSize({ s_icon, s_icon });
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    setSelectionMode(look == Look::Drives ? ExtendedSelection : SingleSelection);
}

void TileView::SetTitle(QString const& title)
{
    m_title = title;
    Arrange();
    viewport()->update();
}

int TileView::verticalOffset() const { return verticalScrollBar()->value(); }

void TileView::Arrange()
{
    m_places.clear();
    m_titles.clear();
    m_height = 0;
    if (!model())
        return;
    bool const isCategories = m_look == Look::Categories;
    bool const isDrives = m_look == Look::Drives;
    int const pitchX = isCategories ? 272 : isDrives ? 226 : 218;
    int const pitchY = isCategories ? 62 : isDrives ? 54 : 58;
    int const left = isCategories ? 22 : isDrives ? 6 : 16;
    int const columns = std::max(1, (viewport()->width() - left) / pitchX);
    int y = isCategories ? 66 : 0;
    int column = 0;
    QString group;
    for (int row = 0; row < model()->rowCount(rootIndex()); ++row) {
        auto const next = model()->index(row, 0, rootIndex()).data(GroupRole).toString();
        if (!isCategories && (row == 0 || next != group)) {
            if (column > 0)
                y += pitchY;
            if (row > 0)
                y += isDrives ? 4 : 11;
            group = next;
            m_titles << Title { group, y };
            y += isDrives ? 24 : 31;
            column = 0;
        }
        if (column == columns) {
            column = 0;
            y += pitchY;
        }
        m_places << QRect(left + column * pitchX, y, pitchX - 8, isDrives ? 49 : s_icon + 6);
        ++column;
    }
    m_height = y + pitchY + 10;
}

void TileView::doItemsLayout()
{
    Arrange();
    QListView::doItemsLayout();
    updateGeometries();
}

void TileView::updateGeometries()
{
    Arrange();
    verticalScrollBar()->setRange(0, std::max(0, m_height - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(20);
}

QRect TileView::visualRect(QModelIndex const& index) const
{
    return index.isValid() && index.row() < m_places.size() ? m_places[index.row()].translated(0, -verticalOffset()) : QRect();
}

QModelIndex TileView::indexAt(QPoint const& point) const
{
    for (int row = 0; row < m_places.size(); ++row) {
        if (m_places[row].contains(point + QPoint(0, verticalOffset())))
            return model()->index(row, 0, rootIndex());
    }
    return {};
}

void TileView::scrollTo(QModelIndex const& index, ScrollHint)
{
    auto const rect = visualRect(index);
    if (rect.top() < 0)
        verticalScrollBar()->setValue(verticalOffset() + rect.top());
    else if (rect.bottom() > viewport()->height())
        verticalScrollBar()->setValue(verticalOffset() + rect.bottom() - viewport()->height());
}

void TileView::setSelection(QRect const& rect, QItemSelectionModel::SelectionFlags flags)
{
    QItemSelection selection;
    for (int row = 0; row < m_places.size(); ++row) {
        auto const index = model()->index(row, 0, rootIndex());
        if (visualRect(index).intersects(rect))
            selection.select(index, index);
    }
    selectionModel()->select(selection, flags);
}

QModelIndex TileView::moveCursor(CursorAction action, Qt::KeyboardModifiers)
{
    int const count = int(m_places.size());
    if (count == 0)
        return {};
    int const now = currentIndex().isValid() ? currentIndex().row() : -1;
    if (now < 0)
        return model()->index(0, 0, rootIndex());
    auto const at = [this](int row) { return model()->index(row, 0, rootIndex()); };
    switch (action) {
    case MoveHome:
        return at(0);
    case MoveEnd:
        return at(count - 1);
    case MoveLeft:
    case MovePrevious:
        return at(std::max(0, now - 1));
    case MoveRight:
    case MoveNext:
        return at(std::min(count - 1, now + 1));
    default:
        break;
    }
    // The next one in the same column
    int const step = action == MoveUp || action == MovePageUp ? -1 : 1;
    for (int row = now + step; row >= 0 && row < count; row += step) {
        if (m_places[row].x() == m_places[now].x())
            return at(row);
    }
    return at(now);
}

void TileView::mousePressEvent(QMouseEvent* event)
{
    m_pressedAt = event->position().toPoint() + QPoint(0, verticalOffset());
    QListView::mousePressEvent(event);
}

// What the user marks with the pointer, from beside the items
QRect TileView::Band() const
{
    if (m_look != Look::Drives || state() != DragSelectingState)
        return {};
    return QRect(m_pressedAt - QPoint(0, verticalOffset()), viewport()->mapFromGlobal(QCursor::pos())).normalized();
}

void TileView::mouseMoveEvent(QMouseEvent* event)
{
    auto const index = indexAt(event->position().toPoint());
    if (m_look != Look::Groups && index != m_hovered) {
        m_hovered = index;
        if (m_look == Look::Categories)
            viewport()->setCursor(index.isValid() ? Qt::PointingHandCursor : Qt::ArrowCursor);
        viewport()->update();
    }
    QListView::mouseMoveEvent(event);
    if (!Band().isNull())
        viewport()->update();
}

void TileView::mouseReleaseEvent(QMouseEvent* event)
{
    QListView::mouseReleaseEvent(event);
    if (m_look == Look::Drives)
        viewport()->update(); // without the rectangle
    // Categories are links.
    if (auto const index = indexAt(event->position().toPoint()); m_look == Look::Categories && index.isValid() && event->button() == Qt::LeftButton)
        Q_EMIT activated(index);
}

void TileView::leaveEvent(QEvent* event)
{
    m_hovered = QModelIndex();
    viewport()->update();
    QListView::leaveEvent(event);
}

void TileView::PaintDrives(QPainter& painter)
{
    painter.fillRect(viewport()->rect(), palette().base());
    int const offset = verticalOffset();
    bool const isClassic = IsClassicExplorer();
    for (auto const& title : m_titles) {
        int count = 0;
        for (int row = 0; row < m_places.size(); ++row)
            count += model()->index(row, 0, rootIndex()).data(GroupRole).toString() == title.text;
        auto const text = QStringLiteral("%1 (%2)").arg(title.text).arg(count);
        if (isClassic) {
            // Black and bold, with a line below that fades away
            auto bold = font();
            bold.setBold(true);
            painter.setFont(bold);
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRect(12, title.y - offset, viewport()->width() - 24, 20), Qt::AlignLeft | Qt::AlignVCenter, text);
            painter.setFont(font());
            QLinearGradient line(4, 0, 304, 0);
            line.setColorAt(0, QColor(150, 185, 225));
            line.setColorAt(1, Qt::transparent);
            painter.fillRect(4, title.y - offset + 20, 300, 1, line);
            continue;
        }
        painter.setPen(QColor(0, 51, 153));
        QRect const line(12, title.y - offset, viewport()->width() - 24, 20);
        painter.drawText(line, Qt::AlignLeft | Qt::AlignVCenter, text);
        int const from = line.left() + fontMetrics().horizontalAdvance(text) + 6;
        painter.fillRect(from, line.center().y() + 1, line.right() - from, 1, QColor(226, 233, 240));
    }
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    for (int row = 0; row < m_places.size(); ++row) {
        auto const index = model()->index(row, 0, rootIndex());
        auto const area = visualRect(index);
        if (!area.intersects(viewport()->rect()))
            continue;
        DrawVistaSelection(painter, area, selectionModel()->isSelected(index), index == m_hovered, hasFocus());
        index.data(Qt::DecorationRole).value<QIcon>().paint(&painter, QRect(area.x() + 2, area.y(), 48, 48));
        double const used = index.data(UsedRole).toDouble();
        // Without a bar, both lines stand together in the middle.
        int const first = area.y() + (used >= 0 ? 1 : 9);
        int const second = area.y() + (used >= 0 ? 32 : 25);
        QRect const text(area.x() + 55, first, area.width() - 58, 15);
        if (isClassic) {
            auto const name = fontMetrics().elidedText(index.data().toString(), Qt::ElideMiddle, text.width());
            auto const detail = index.data(DetailRole).toString();
            int const wide = std::min(text.width(), std::max({ used >= 0 ? 116 : 0, fontMetrics().horizontalAdvance(name), fontMetrics().horizontalAdvance(detail) }) + 2);
            bool const isSelected = selectionModel()->isSelected(index);
            painter.setPen(DrawClassicSelection(painter, QRect(text.x() - 1, first + 2, wide, second + 9 - first), isSelected, hasFocus()));
            painter.drawText(text.translated(0, 1), Qt::AlignLeft | Qt::AlignVCenter, name);
            if (used >= 0) {
                QRect const bar(text.x() - 1, area.y() + 17, 116, 13);
                if (isSelected)
                    painter.fillRect(bar.adjusted(-1, -1, 1, 1), palette().color(QPalette::Base));
                DrawClassicMeter(painter, bar, used);
            }
            painter.drawText(QRect(text.x(), used >= 0 ? area.y() + 29 : second + 1, text.width(), 15), Qt::AlignLeft | Qt::AlignVCenter, detail);
            continue;
        }
        painter.setPen(Qt::black);
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(index.data().toString(), Qt::ElideMiddle, text.width()));
        if (skin && used >= 0) {
            QRect const bar(text.x(), area.y() + 17, 157, 14);
            QtCanvas canvas(painter);
            skin->Draw(canvas, FromQRect(bar), "progress.bar");
            painter.save();
            painter.setClipRect(bar.adjusted(0, 0, -int(bar.width() * (1 - std::min(used, 1.0))), 0));
            skin->Draw(canvas, FromQRect(bar), used > 0.9 ? "progress.fill(error)" : "progress.fill(partial)");
            painter.restore();
        }
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(QRect(text.x(), second, text.width(), 15), Qt::AlignLeft | Qt::AlignVCenter, index.data(DetailRole).toString());
    }
    if (auto const band = Band(); !band.isNull()) {
        QStyleOptionRubberBand option;
        option.initFrom(viewport());
        option.rect = band;
        option.shape = QRubberBand::Rectangle;
        style()->drawControl(QStyle::CE_RubberBand, &option, &painter, viewport());
    }
}

void TileView::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    if (m_look == Look::Drives) {
        PaintDrives(painter);
        return;
    }
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const isCategories = m_look == Look::Categories;
    int const offset = verticalOffset();
    auto bold = font();
    bold.setBold(true);
    bool const isClassic = !theme.GetSkin();
    if (isCategories) {
        auto const& style = ShellStyle::Current();
        auto const area = viewport()->rect();
        painter.fillRect(area, isClassic ? ToQColor(theme[ColorRole::Window]) : style.page);
        if (!isClassic) {
            auto const picture = ShellStyle::Get(ShellStyle::Control);
            painter.drawPixmap(area.width() - picture.width(), area.height() - 1 - picture.height(), picture);
            painter.fillRect(0, area.height() - 1, area.width(), 1, Qt::white);
            QLinearGradient edge(0, 0, 0, area.height());
            edge.setColorAt(0, style.edge);
            edge.setColorAt(1, style.page);
            painter.fillRect(0, 0, 1, area.height(), edge);
        }
        QFont large(QStringLiteral("Franklin Gothic Medium"));
        large.setPixelSize(28);
        large.setBold(true);
        large.setStyleStrategy(QFont::PreferAntialias);
        painter.setFont(large);
        painter.setPen(isClassic ? ToQColor(theme[ColorRole::WindowText]) : style.title);
        painter.drawText(QRect(25, 21 - offset, viewport()->width(), 40), Qt::AlignLeft | Qt::AlignTop, m_title);
    } else {
        painter.fillRect(viewport()->rect(), palette().base());
        for (auto const& title : m_titles) {
            painter.setFont(bold);
            painter.setPen(ToQColor(theme[ColorRole::WindowText]));
            painter.drawText(13, title.y + 14 - offset, title.text);
            QLinearGradient line(0, 0, 300, 0);
            line.setColorAt(0, QColor(0x70bfff));
            line.setColorAt(1, Qt::white);
            painter.fillRect(0, title.y + 18 - offset, 300, 1, line);
        }
    }
    for (int row = 0; row < m_places.size(); ++row) {
        auto const index = model()->index(row, 0, rootIndex());
        auto const area = visualRect(index);
        if (!area.intersects(viewport()->rect()))
            continue;
        bool const isSelected = !isCategories && selectionModel()->isSelected(index);
        auto const icon = index.data(Qt::DecorationRole).value<QIcon>();
        icon.paint(&painter, QRect(area.x(), area.y() + 3, s_icon, s_icon), Qt::AlignCenter, isSelected ? QIcon::Selected : QIcon::Normal);
        auto const text = index.data().toString();
        auto const detail = index.data(DetailRole).toString();
        auto used = isCategories ? bold : font();
        used.setUnderline(isCategories && index == m_hovered);
        painter.setFont(used);
        QRect place(area.x() + s_icon + (isCategories ? 6 : 4), area.y(), area.width() - s_icon - 8, area.height());
        auto const all = detail.isEmpty() ? text : text + QLatin1Char('\n') + detail;
        auto const box = painter.fontMetrics().boundingRect(place, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, all);
        if (isSelected)
            painter.fillRect(box.adjusted(-2, -1, 2, 1), palette().color(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
        painter.setPen(isCategories && !isClassic ? QColor(Qt::white) : isSelected && hasFocus() ? palette().color(QPalette::HighlightedText) : ToQColor(theme[ColorRole::WindowText]));
        painter.drawText(box, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, text);
        if (!detail.isEmpty()) {
            if (!isSelected)
                painter.setPen(ToQColor(theme[ColorRole::GrayText]));
            painter.drawText(box, Qt::AlignBottom | Qt::AlignLeft, detail);
        }
    }
}

}
