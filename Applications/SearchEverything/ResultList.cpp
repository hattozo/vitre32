// SPDX-License-Identifier: BSD-2-Clause
#include "ResultList.h"

#include <LibVitreExplorer/VistaBars.h>
#include <LibVitreExplorer/VistaViews.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QDateTime>
#include <QDrag>
#include <QFile>
#include <QFontInfo>
#include <QHeaderView>
#include <QLocale>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QTextOption>
#include <QUrl>

#include <algorithm>

namespace Vitre {

static constexpr std::array s_sorts { Index::Sort::Name, Index::Sort::Path, Index::Sort::Size, Index::Sort::Modified }; // of the columns

static QString Text(std::string const& path) { return QFile::decodeName(path.c_str()); }
static QString NameIn(QString const& path) { return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1); }
static QString FolderIn(QString const& path) { return path.left(std::max<qsizetype>(1, path.lastIndexOf(QLatin1Char('/')))); }

ResultList::ResultList()
    : m_header(new QHeaderView(Qt::Horizontal, this))
    , m_columns(new QStandardItemModel(0, 4, this))
    , m_thumbnails(nullptr, 256)
    , m_usualFont(QFontInfo(font()).pixelSize())
{
    connect(&m_thumbnails, &Thumbnails::Ready, viewport(), qOverload<>(&QWidget::update));
    m_columns->setHorizontalHeaderLabels({ tr("Name"), tr("Path"), tr("Size"), tr("Date Modified") });
    m_columns->horizontalHeaderItem(Size)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    for (int const column : { int(Name), int(Path), int(Modified) })
        m_columns->horizontalHeaderItem(column)->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_header->setModel(m_columns);
    m_header->setSectionsClickable(true);
    m_header->setHighlightSections(false);
    m_header->setSortIndicatorShown(true);
    m_header->setSortIndicator(0, Qt::AscendingOrder);
    m_header->setStretchLastSection(false);
    for (auto const& [column, width] : { std::pair { Name, 220 }, { Path, 290 }, { Size, 80 }, { Modified, 130 } })
        m_header->resizeSection(column, width);
    connect(m_header, &QHeaderView::sectionResized, this, [this] {
        Arrange();
        viewport()->update();
    });
    connect(m_header, &QHeaderView::sectionMoved, viewport(), qOverload<>(&QWidget::update));
    connect(m_header, &QHeaderView::sectionClicked, this, [this](int column) {
        auto const sort = s_sorts[std::size_t(column)];
        // The largest and the newest ones are what most look for.
        SortBy(sort, sort == m_sort ? !m_isDescending : column == Size || column == Modified);
        Q_EMIT SortChanged();
    });
    setFocusPolicy(Qt::StrongFocus);
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_Hover);
    viewport()->setBackgroundRole(QPalette::Base);
    verticalScrollBar()->setSingleStep(3);
    setAccessibleName(tr("Files"));
}

int ResultList::RowHeight() const
{
    int const line = fontMetrics().height();
    return m_view != View::Details ? PictureSize() + 2 * line + 14 : std::max(XdgPaths::IsSince("Vista") ? 18 : 17, line + 2);
}

int ResultList::PictureSize() const { return m_view == View::ExtraLarge ? 256 : m_view == View::Large ? 96 : 48; }

void ResultList::SetView(View view)
{
    // What was at the top stays there.
    auto const first = quint64(verticalScrollBar()->value()) * quint64(PerLine());
    m_view = view;
    m_header->setVisible(view == View::Details);
    Arrange();
    verticalScrollBar()->setValue(int(first / quint64(PerLine())));
    AskForVisible();
    viewport()->update();
}

void ResultList::SetZoom(int percent)
{
    auto changed = font();
    changed.setPixelSize(std::max(6, m_usualFont * percent / 100));
    setFont(changed);
    m_header->setFont(changed);
    Arrange();
    AskForVisible();
    viewport()->update();
}

void ResultList::SortBy(Index::Sort sort, bool isDescending)
{
    m_sort = sort;
    m_isDescending = isDescending;
    // Not every order has a column.
    auto const column = std::ranges::find(s_sorts, sort);
    m_header->setSortIndicator(column == s_sorts.end() ? -1 : int(column - s_sorts.begin()), isDescending ? Qt::DescendingOrder : Qt::AscendingOrder);
}

QByteArray ResultList::HeaderState() const { return m_header->saveState(); }

void ResultList::RestoreHeader(QByteArray const& state)
{
    m_header->restoreState(state);
    SortBy(m_sort, m_isDescending);
}

void ResultList::SetResult(FileIndex::Result const& result, bool keepsPlace)
{
    m_count = result.count;
    m_asked.clear();
    auto const before = std::exchange(m_pages, {});
    // Until the new rows come, the ones from before are better than none.
    if (keepsPlace)
        m_pages = before;
    m_pages[0] = result.rows;
    if (!keepsPlace) {
        m_selected.clear();
        m_current = m_anchor = m_hovered = -1;
    }
    Arrange();
    if (!keepsPlace)
        verticalScrollBar()->setValue(0);
    AskForVisible();
    viewport()->update();
    Q_EMIT SelectionChanged();
}

void ResultList::SetRows(quint32 first, QList<Index::Row> const& rows)
{
    if (first % Page != 0)
        return;
    m_pages[first / Page] = rows;
    // What is far away can be asked for again.
    auto const middle = quint32(quint64(verticalScrollBar()->value()) * quint64(PerLine()) / Page);
    while (m_pages.size() > 400) {
        auto const farthest = middle - std::min(middle, m_pages.begin()->first) > std::max(middle, m_pages.rbegin()->first) - middle ? m_pages.begin() : std::prev(m_pages.end());
        m_asked.erase(farthest->first);
        m_pages.erase(farthest);
    }
    viewport()->update();
}

Index::Row const* ResultList::RowOf(quint64 row) const
{
    auto const it = m_pages.find(quint32(row / Page));
    return it != m_pages.end() && qsizetype(row % Page) < it->second.size() ? &it->second[qsizetype(row % Page)] : nullptr;
}

void ResultList::AskForVisible()
{
    if (!m_count)
        return;
    auto const wide = quint64(PerLine());
    auto const first = std::min(quint64(verticalScrollBar()->value()) * wide, m_count - 1);
    auto const last = std::min(first + (quint64(VisibleRows()) + 2) * wide, m_count - 1);
    for (auto page = quint32(first / Page); page <= quint32(last / Page); ++page) {
        if (std::exchange(m_asked[page], true))
            continue;
        Q_EMIT RowsWanted(page * Page, Page);
    }
}

void ResultList::Arrange()
{
    bool const isDetails = m_view == View::Details;
    int const height = isDetails ? m_header->sizeHint().height() : 0;
    setViewportMargins(0, height, 0, 0);
    m_header->setGeometry(viewport()->x(), viewport()->y() - height, viewport()->width(), height);
    // A scrollbar counts with 31 bits, which are enough for two thousand million files.
    verticalScrollBar()->setRange(0, int(std::min<quint64>(Lines() > quint64(VisibleRows()) ? Lines() - quint64(VisibleRows()) : 0, 0x7fffffff)));
    verticalScrollBar()->setPageStep(VisibleRows());
    verticalScrollBar()->setSingleStep(isDetails ? 3 : 1);
    horizontalScrollBar()->setRange(0, !isDetails ? 0 : std::max(0, m_header->length() - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    m_header->setOffset(horizontalScrollBar()->value());
}

void ResultList::resizeEvent(QResizeEvent*)
{
    Arrange();
    AskForVisible();
}

void ResultList::scrollContentsBy(int, int)
{
    m_header->setOffset(horizontalScrollBar()->value());
    AskForVisible();
    viewport()->update();
}

QIcon ResultList::IconOf(Index::Row const& row) const
{
    if (row.isDirectory)
        return QIcon::fromTheme(QStringLiteral("folder"));
    // By the ending only, as reading each file would take too long.
    auto const name = NameIn(Text(row.path));
    auto const dot = name.lastIndexOf(QLatin1Char('.'));
    auto const ending = dot > 0 ? name.mid(dot).toLower() : QString();
    auto it = m_icons.find(ending);
    if (it == m_icons.end())
        it = m_icons.insert(ending, Launcher::IconForFile(QFileInfo(QStringLiteral("/nonexistent/file") + ending)));
    return *it;
}

void ResultList::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    if (m_view != View::Details) {
        PaintPictures(painter);
        return;
    }
    int const height = RowHeight();
    bool const isActive = hasFocus() || !window()->isActiveWindow();
    bool const isVista = HasVistaExplorer() && !IsClassicExplorer();
    auto const place = [&](Column column) { return QRect(m_header->sectionViewportPosition(column), 0, m_header->sectionSize(column), height); };
    for (quint64 row = quint64(verticalScrollBar()->value()); row < m_count; ++row) {
        int const y = int(row - quint64(verticalScrollBar()->value())) * height;
        if (y >= viewport()->height())
            break;
        auto const* data = RowOf(row);
        if (!data)
            continue;
        auto const path = Text(data->path);
        bool const isSelected = IsSelected(row);
        auto const name = place(Name).translated(0, y);
        painter.save();
        painter.setClipRect(name.adjusted(0, 0, -1, 0));
        QRect const icon(name.x() + 3, y + (height - 16) / 2, 16, 16);
        QRect const text(icon.right() + 4, y, name.right() - icon.right() - 7, height);
        auto const shown = fontMetrics().elidedText(NameIn(path), Qt::ElideRight, text.width() - 3);
        if (isVista) {
            painter.setClipping(false);
            DrawVistaSelection(painter, QRect(1, y, viewport()->width() - 2, height), isSelected, qint64(row) == m_hovered, hasFocus());
            painter.setPen(Qt::black);
        } else {
            // Only the name is marked, as in Explorer.
            if (isSelected)
                painter.fillRect(QRect(text.x() - 2, y, fontMetrics().horizontalAdvance(shown) + 5, height), palette().color(isActive ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
            painter.setPen(palette().color(isActive ? QPalette::Active : QPalette::Inactive, isSelected ? QPalette::HighlightedText : QPalette::Text));
        }
        painter.setClipRect(name.adjusted(0, 0, -1, 0));
        IconOf(*data).paint(&painter, icon);
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, shown);
        painter.restore();
        auto const other = [&](Column column, QString const& value, Qt::Alignment alignment) {
            auto const area = place(column).translated(0, y).adjusted(5, 0, -6, 0);
            painter.setPen(isVista ? QColor(109, 109, 109) : palette().color(QPalette::Text));
            painter.drawText(area, int(alignment | Qt::AlignVCenter) | int(Qt::TextSingleLine), fontMetrics().elidedText(value, column == Path ? Qt::ElideMiddle : Qt::ElideRight, area.width()));
        };
        other(Path, FolderIn(path), Qt::AlignLeft);
        if (!data->isDirectory)
            other(Size, tr("%1 KB").arg(QLocale().toString((data->size + 1023) / 1024)), Qt::AlignRight);
        if (data->modified)
            other(Modified, ShortDateTime(QDateTime::fromSecsSinceEpoch(data->modified)), Qt::AlignLeft);
        if (qint64(row) == m_current && hasFocus() && !isVista) {
            QStyleOptionFocusRect option;
            option.initFrom(this);
            option.rect = QRect(text.x() - 2, y, fontMetrics().horizontalAdvance(shown) + 5, height);
            style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
        }
    }
}

// As the large icons of Explorer
void ResultList::PaintPictures(QPainter& painter)
{
    int const high = RowHeight();
    int const wide = CellWidth();
    int const picture = PictureSize();
    int const line = fontMetrics().height();
    bool const isActive = hasFocus() || !window()->isActiveWindow();
    bool const isVista = HasVistaExplorer() && !IsClassicExplorer();
    auto row = quint64(verticalScrollBar()->value()) * quint64(PerLine());
    for (int y = 0; y < viewport()->height() && row < m_count; y += high) {
        for (int column = 0; column < PerLine() && row < m_count; ++column, ++row) {
            auto const* data = RowOf(row);
            if (!data)
                continue;
            QRect const cell(column * wide, y, wide, high);
            auto const path = Text(data->path);
            bool const isSelected = IsSelected(row);
            if (isVista)
                DrawVistaSelection(painter, cell.adjusted(2, 1, -2, -1), isSelected, qint64(row) == m_hovered, hasFocus());
            QRect const place(cell.x() + (wide - picture) / 2, y + 5, picture, picture);
            // Only for local names that end like a picture, so that nothing else is opened
            QFileInfo const file(path);
            auto const thumbnail = !data->isDirectory && Thumbnails::IsPicture(file) ? m_thumbnails.For(file) : QPixmap();
            if (thumbnail.isNull()) {
                IconOf(*data).paint(&painter, picture <= 48 ? place : place.adjusted(picture / 8, picture / 8, -picture / 8, -picture / 8));
            } else {
                QRect target({}, thumbnail.size().scaled(place.size(), Qt::KeepAspectRatio).boundedTo(thumbnail.size()));
                target.moveCenter(place.center());
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawPixmap(target, thumbnail);
            }
            // Two lines of its name, as names without spaces break anywhere
            QTextOption option(Qt::AlignHCenter | Qt::AlignTop);
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            QRect const area(cell.x() + 4, place.bottom() + 4, wide - 8, 2 * line);
            auto const name = fontMetrics().elidedText(NameIn(path), Qt::ElideMiddle, 2 * area.width() - 16);
            if (isSelected && !isVista)
                painter.fillRect(area, palette().color(isActive ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
            painter.setPen(isVista ? QColor(Qt::black) : palette().color(isActive ? QPalette::Active : QPalette::Inactive, isSelected ? QPalette::HighlightedText : QPalette::Text));
            painter.drawText(QRectF(area), name, option);
        }
    }
}

// The selection

bool ResultList::IsSelected(quint64 row) const
{
    auto it = m_selected.upper_bound(row);
    return it != m_selected.begin() && (--it)->second >= row;
}

void ResultList::Add(quint64 first, quint64 last)
{
    auto it = m_selected.upper_bound(first);
    if (it != m_selected.begin() && std::prev(it)->second + 1 >= first)
        --it;
    while (it != m_selected.end() && it->first <= last + 1) {
        first = std::min(first, it->first);
        last = std::max(last, it->second);
        it = m_selected.erase(it);
    }
    m_selected[first] = last;
}

void ResultList::Remove(quint64 row)
{
    if (!IsSelected(row))
        return;
    auto const it = std::prev(m_selected.upper_bound(row));
    auto const [first, last] = *it;
    m_selected.erase(it);
    if (first < row)
        m_selected[first] = row - 1;
    if (row < last)
        m_selected[row + 1] = last;
}

quint64 ResultList::SelectedCount() const
{
    quint64 count = 0;
    for (auto const& [first, last] : m_selected)
        count += last - first + 1;
    return count;
}

QStringList ResultList::Selection() const
{
    QStringList paths;
    for (auto const& [number, rows] : m_pages) {
        for (qsizetype i = 0; i < rows.size(); ++i) {
            if (IsSelected(quint64(number) * Page + quint64(i)))
                paths << Text(rows[i].path);
        }
    }
    return paths;
}

std::optional<Index::Row> ResultList::CurrentRow() const
{
    auto const* row = m_current >= 0 ? RowOf(quint64(m_current)) : nullptr;
    return row ? std::optional(*row) : std::nullopt;
}

void ResultList::SelectAll()
{
    if (!m_count)
        return;
    m_selected.clear();
    m_selected[0] = m_count - 1;
    viewport()->update();
    Q_EMIT SelectionChanged();
}

void ResultList::Choose(qint64 row, Qt::KeyboardModifiers modifiers)
{
    bool const isControl = modifiers & Qt::ControlModifier;
    if (row < 0 || quint64(row) >= m_count) {
        if (!isControl)
            m_selected.clear();
    } else if ((modifiers & Qt::ShiftModifier) && m_anchor >= 0) {
        if (!isControl)
            m_selected.clear();
        Add(quint64(std::min(m_anchor, row)), quint64(std::max(m_anchor, row)));
    } else if (isControl) {
        IsSelected(quint64(row)) ? Remove(quint64(row)) : Add(quint64(row), quint64(row));
        m_anchor = row;
    } else {
        m_selected.clear();
        Add(quint64(row), quint64(row));
        m_anchor = row;
    }
    if (row >= 0)
        m_current = row;
    viewport()->update();
    Q_EMIT SelectionChanged();
}

void ResultList::ShowRow(qint64 row)
{
    auto const first = qint64(verticalScrollBar()->value());
    auto const line = row / PerLine();
    if (line < first)
        verticalScrollBar()->setValue(int(line));
    else if (line >= first + VisibleRows())
        verticalScrollBar()->setValue(int(line - VisibleRows() + 1));
}

// The mouse and the keyboard

qint64 ResultList::RowAt(QPoint at) const
{
    int const column = m_view == View::Details ? 0 : at.x() / CellWidth();
    auto const row = (qint64(verticalScrollBar()->value()) + at.y() / RowHeight()) * PerLine() + column;
    return at.y() >= 0 && at.x() >= 0 && column < PerLine() && quint64(row) < m_count ? row : -1;
}

bool ResultList::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave) {
        auto const row = event->type() == QEvent::HoverLeave ? -1 : RowAt(static_cast<QHoverEvent*>(event)->position().toPoint());
        if (std::exchange(m_hovered, row) != row)
            viewport()->update();
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void ResultList::mousePressEvent(QMouseEvent* event)
{
    auto const row = RowAt(event->position().toPoint());
    m_pressedAt = event->position().toPoint();
    m_pressed = -1;
    if (row >= 0 && IsSelected(quint64(row)) && !(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
        // The others stay in case all of them are dragged, or have a menu.
        m_current = row;
        m_pressed = event->button() == Qt::LeftButton ? row : -1;
        viewport()->update();
        return;
    }
    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)
        Choose(row, event->modifiers());
}

void ResultList::mouseMoveEvent(QMouseEvent* event)
{
    if (!(event->buttons() & Qt::LeftButton) || (event->position().toPoint() - m_pressedAt).manhattanLength() < QApplication::startDragDistance() || RowAt(m_pressedAt) < 0)
        return;
    QList<QUrl> urls;
    for (auto const& path : Selection())
        urls << QUrl::fromLocalFile(path);
    if (urls.isEmpty())
        return;
    m_pressed = -1;
    auto* drag = new QDrag(this);
    auto* data = new QMimeData;
    data->setUrls(urls);
    drag->setMimeData(data);
    if (auto const row = CurrentRow())
        drag->setPixmap(IconOf(*row).pixmap(32, 32));
    drag->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::CopyAction);
}

void ResultList::mouseReleaseEvent(QMouseEvent*)
{
    if (auto const row = std::exchange(m_pressed, -1); row >= 0)
        Choose(row, {});
}

void ResultList::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (auto const* row = event->button() == Qt::LeftButton && RowAt(event->position().toPoint()) >= 0 ? RowOf(quint64(RowAt(event->position().toPoint()))) : nullptr)
        Q_EMIT Opened(Text(row->path));
}

void ResultList::contextMenuEvent(QContextMenuEvent* event)
{
    if (event->reason() == QContextMenuEvent::Keyboard && m_current >= 0) {
        ShowRow(m_current);
        Q_EMIT MenuWanted(viewport()->mapToGlobal(QPoint(int(m_current % PerLine()) * CellWidth() % viewport()->width() + 30, int(m_current / PerLine() - verticalScrollBar()->value() + 1) * RowHeight())));
        return;
    }
    if (!m_selected.empty())
        Q_EMIT MenuWanted(event->globalPos());
}

void ResultList::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::SelectAll)) {
        SelectAll();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        for (auto const& path : Selection().mid(0, 20))
            Q_EMIT Opened(path);
        return;
    }
    auto const last = qint64(m_count) - 1;
    auto to = m_current;
    switch (event->key()) {
    case Qt::Key_Up: to = to < 0 ? 0 : std::max<qint64>(to % PerLine(), to - PerLine()); break;
    case Qt::Key_Down: to = to < 0 ? 0 : std::min(last, to + PerLine()); break;
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (m_view == View::Details) {
            QAbstractScrollArea::keyPressEvent(event);
            return;
        }
        to = std::clamp<qint64>(to + (event->key() == Qt::Key_Left ? -1 : 1), 0, std::max<qint64>(0, last));
        break;
    case Qt::Key_PageUp: to = std::max<qint64>(0, to - VisibleRows() * PerLine()); break;
    case Qt::Key_PageDown: to = std::min(last, to + VisibleRows() * PerLine()); break;
    case Qt::Key_Home: to = 0; break;
    case Qt::Key_End: to = last; break;
    default:
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    if (last < 0)
        return;
    Choose(to, event->modifiers() & Qt::ShiftModifier);
    ShowRow(to);
}

}
