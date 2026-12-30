// SPDX-License-Identifier: BSD-2-Clause
#include "GroupedFiles.h"

#include "CheckBoxes.h"

#include "FileTable.h"
#include "VistaBars.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileModel.h>

#include <QApplication>
#include <QCollator>
#include <QContextMenuEvent>
#include <QHeaderView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QCoreApplication>
#include <QDirIterator>
#include <QLocale>
#include <QPointer>
#include <QScrollBar>
#include <QSet>
#include <QThread>
#include <QStyleOptionRubberBand>

#include <algorithm>

namespace Vitre {

// As measured in Windows 7
static constexpr int s_left = 12;
static constexpr int s_heading = 32;
static constexpr int s_header = 27;
static constexpr int s_rowHeight = 21;
static constexpr int s_iconsLeft = 14;
static constexpr int s_placeLine = 16; // a heading with a folder below the name is this much higher
static constexpr int s_placeGap = 15;  // and further from what is above it
// As filmed on a real computer: evenly, and files that come back are first seen when
// two fifths of them are there. Virtual machines show nothing of it.
static constexpr int s_slideTime = 175;
static constexpr double s_firstSeen = 0.4;
static constexpr int s_mostFound = 20000;

FileGroup GroupOf(GroupBy by, QString const& name, bool isFolder, qint64 size, QDateTime const& modified, QString const& type, QDate today)
{
    auto const tr = [](char const* text) { return QCoreApplication::translate("Vitre::GroupedFiles", text); };
    switch (by) {
    case GroupBy::None:
    case GroupBy::Location:
    case GroupBy::Song:
    case GroupBy::AllNames:
    case GroupBy::Rating:
    case GroupBy::Tag:
    case GroupBy::Album:
    case GroupBy::Artist:
    case GroupBy::Genre:
        break;
    // The newest first
    case GroupBy::Month:
    case GroupBy::Day:
    case GroupBy::Year: {
        if (!modified.isValid())
            return { tr("Unspecified"), INT_MAX };
        auto const day = modified.date();
        if (by == GroupBy::Year)
            return { QString::number(day.year()), -day.year() };
        if (by == GroupBy::Month)
            return { QLocale().toString(day, QStringLiteral("MMMM yyyy")), -(day.year() * 12 + day.month()) };
        return { QLocale().toString(day, QLocale::LongFormat), -int(day.toJulianDay()) };
    }
    case GroupBy::Name: {
        auto const first = name.isEmpty() ? QChar() : name.at(0).toUpper();
        if (first.isDigit())
            return { tr("0 \u2013 9"), 0 };
        if (first >= QLatin1Char('A') && first <= QLatin1Char('H'))
            return { tr("A \u2013 H"), 1 };
        if (first >= QLatin1Char('I') && first <= QLatin1Char('P'))
            return { tr("I \u2013 P"), 2 };
        if (first >= QLatin1Char('Q') && first <= QLatin1Char('Z'))
            return { tr("Q \u2013 Z"), 3 };
        return { tr("Other"), 4 };
    }
    case GroupBy::Modified: {
        // From the oldest to the newest
        if (!modified.isValid())
            return { tr("Unspecified"), 0 };
        auto const day = modified.date();
        if (day >= today)
            return { tr("Today"), 8 };
        if (day == today.addDays(-1))
            return { tr("Yesterday"), 7 };
        // Weeks begin on Sunday.
        auto const week = today.addDays(-(today.dayOfWeek() % 7));
        if (day >= week)
            return { tr("Earlier this week"), 6 };
        if (day >= week.addDays(-7))
            return { tr("Last week"), 5 };
        if (day.year() == today.year() && day.month() == today.month())
            return { tr("Earlier this month"), 4 };
        if (auto const last = today.addMonths(-1); day.year() == last.year() && day.month() == last.month())
            return { tr("Last month"), 3 };
        if (day.year() == today.year())
            return { tr("Earlier this year"), 2 };
        return { tr("A long time ago"), 1 };
    }
    case GroupBy::Type:
        return { type, 0 };
    case GroupBy::Size: {
        if (isFolder)
            return { tr("Unspecified"), 8 };
        static constexpr qint64 kilo = 1024;
        static constexpr qint64 mega = 1024 * kilo;
        if (size == 0)
            return { tr("Empty (0 KB)"), 0 };
        if (size <= 10 * kilo)
            return { tr("Tiny (0 \u2013 10 KB)"), 1 };
        if (size <= 100 * kilo)
            return { tr("Small (10 \u2013 100 KB)"), 2 };
        if (size <= mega)
            return { tr("Medium (100 KB \u2013 1 MB)"), 3 };
        if (size <= 16 * mega)
            return { tr("Large (1 \u2013 16 MB)"), 4 };
        if (size <= 128 * mega)
            return { tr("Huge (16 \u2013 128 MB)"), 5 };
        return { tr("Gigantic (>128 MB)"), 6 };
    }
    }
    return {};
}

GroupedFiles::GroupedFiles(QWidget* parent)
    : QAbstractItemView(parent)
    , m_header(new QHeaderView(Qt::Horizontal, this))
    , m_cells(FileTable::MakeCells(this))
    , m_iconCells(new IconCells(*this))
{
    CheckBoxes::Add(*this);
    setItemDelegate(m_cells);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollMode(ScrollPerPixel);
    setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_Hover);
    m_header->setSectionsClickable(true);
    m_header->setSortIndicatorShown(true);
    m_header->setSectionsMovable(true);
    m_header->setFirstSectionMovable(true);
    m_header->setStretchLastSection(false);
    m_header->setHighlightSections(false);
    m_choose.setSingleShot(true);
    connect(&m_choose, &QTimer::timeout, this, [this] {
        if (m_clicked >= 0 && m_clicked < m_groups.size())
            SelectGroup(m_clicked, m_adds);
        m_clicked = -1;
    });
    m_slides.setInterval(12);
    connect(&m_slides, &QTimer::timeout, this, [this] {
        bool const folds = m_folded.contains(m_sliding);
        double const part = std::min(1.0, double(m_slideTime.elapsed()) / s_slideTime + (folds ? 0 : s_firstSeen));
        m_shown = folds ? 1 - part : part;
        if (part >= 1) {
            m_slides.stop();
            m_sliding.clear();
        }
        Arrange();
        viewport()->update();
    });
    m_rebuild.setSingleShot(true);
    connect(&m_rebuild, &QTimer::timeout, this, &GroupedFiles::Rebuild);
    connect(m_header, &QHeaderView::sectionResized, this, [this] {
        Arrange();
        viewport()->update();
    });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, m_header, &QHeaderView::setOffset);
}

GroupedFiles::~GroupedFiles()
{
    if (m_isStopped)
        *m_isStopped = true;
}

// All files below the folders. That can be many, on a slow disk.
void GroupedFiles::LookForAll()
{
    if (m_isStopped)
        *m_isStopped = true;
    m_isStopped = std::make_shared<std::atomic<bool>>(false);
    m_found.clear();
    auto const* files = qobject_cast<FileModel const*>(model());
    if (!files || !rootIndex().isValid())
        return;
    QStringList folders;
    for (auto const& folder : HasFolders() ? m_folders : QList<QPersistentModelIndex> { rootIndex() })
        folders << files->filePath(folder);
    auto* thread = QThread::create([folders, by = m_by, describe = describe, isStopped = m_isStopped, view = QPointer(this)] {
        QList<Found> found;
        QSet<QString> known; // one folder may be in another
        for (auto const& folder : folders) {
            for (QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories); it.hasNext() && !*isStopped && found.size() < s_mostFound;) {
                auto const path = it.next();
                if (known.contains(path))
                    continue;
                known.insert(path);
                found << Found { path, describe && by >= GroupBy::Rating ? describe(by, path) : QString() };
            }
        }
        QMetaObject::invokeMethod(qApp, [view, isStopped, found = std::move(found)] {
            if (*isStopped || !view)
                return;
            view->m_found = found;
            view->Rebuild();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void GroupedFiles::setModel(QAbstractItemModel* model)
{
    QAbstractItemView::setModel(model);
    m_header->setModel(model);
    auto const changed = [this] {
        // What is shown now may be gone.
        if (isVisible())
            m_rebuild.start(0);
        else
            m_entries.clear();
    };
    connect(model, &QAbstractItemModel::rowsInserted, this, changed);
    connect(model, &QAbstractItemModel::rowsRemoved, this, changed);
    connect(model, &QAbstractItemModel::layoutChanged, this, changed);
    connect(model, &QAbstractItemModel::modelReset, this, changed);
}

void GroupedFiles::setRootIndex(QModelIndex const& index)
{
    QAbstractItemView::setRootIndex(index);
    m_folded.clear();
    m_folders.clear();
    m_found.clear();
    m_by = GroupBy::None;
    verticalScrollBar()->setValue(0);
    Rebuild();
}

void GroupedFiles::SetFolders(QList<QModelIndex> const& folders)
{
    m_folders.clear();
    for (auto const& folder : folders)
        m_folders << QPersistentModelIndex(folder);
    Rebuild();
}

void GroupedFiles::ShowSorted(int column, Qt::SortOrder order)
{
    QSignalBlocker const quiet(m_header);
    m_header->setSortIndicator(column, order);
    m_header->viewport()->update();
    if (HasFolders())
        m_rebuild.start(0);
}

// The model only sorts within each folder.
QList<QModelIndex> GroupedFiles::FilesOfAll() const
{
    auto const* files = static_cast<FileModel const*>(model());
    QList<QModelIndex> all;
    if (IsFlat(m_by)) {
        for (auto const& found : m_found) {
            if (auto const index = files->index(found.path); index.isValid())
                all << index;
        }
    }
    for (auto const& folder : IsFlat(m_by) ? QList<QPersistentModelIndex> {} : m_folders) {
        for (int row = 0; folder.isValid() && row < files->rowCount(folder); ++row)
            all << files->index(row, 0, folder);
    }
    QCollator names;
    names.setNumericMode(true);
    names.setCaseSensitivity(Qt::CaseInsensitive);
    int const column = m_header->sortIndicatorSection();
    bool const descends = m_header->sortIndicatorOrder() == Qt::DescendingOrder;
    std::ranges::stable_sort(all, [&](auto const& a, auto const& b) {
        if (files->isDir(a) != files->isDir(b))
            return files->isDir(a) != descends;
        int order = 0;
        if (column == FileModel::Modified)
            order = files->lastModified(a) < files->lastModified(b) ? -1 : files->lastModified(b) < files->lastModified(a) ? 1 : 0;
        else if (column == FileModel::Size)
            order = files->size(a) < files->size(b) ? -1 : files->size(a) > files->size(b) ? 1 : 0;
        else if (column == FileModel::Type)
            order = names.compare(a.siblingAtColumn(column).data().toString(), b.siblingAtColumn(column).data().toString());
        if (order == 0)
            order = names.compare(files->fileName(a), files->fileName(b));
        return descends ? order > 0 : order < 0;
    });
    return all;
}

void GroupedFiles::SetGroups(GroupBy by, bool descends)
{
    m_by = by;
    m_descends = descends;
    m_folded.clear();
    if (IsFlat(by))
        LookForAll();
    Rebuild();
}

void GroupedFiles::ShowDetails()
{
    m_icons.reset();
    setItemDelegate(m_cells);
    updateGeometries();
    viewport()->update();
}

void GroupedFiles::ShowIcons(VistaIcons::Size size)
{
    m_icons = size;
    m_iconCells->Set(size);
    setItemDelegate(m_iconCells);
    updateGeometries();
    viewport()->update();
}

void GroupedFiles::Rebuild()
{
    m_entries.clear();
    m_byFile.clear();
    m_groups.clear();
    auto const* files = qobject_cast<FileModel const*>(model());
    if (files && (m_by != GroupBy::None || HasFolders()) && rootIndex().isValid()) {
        auto const today = QDate::currentDate();
        std::vector<std::pair<FileGroup, QList<QModelIndex>>> groups;
        QList<QModelIndex> all;
        QHash<QString, QString> texts;
        for (auto const& found : std::as_const(m_found)) {
            if (!found.text.isEmpty())
                texts.insert(found.path, found.text);
        }
        QStringList places;
        for (auto const& folder : std::as_const(m_folders))
            places << files->filePath(folder);
        auto const describe = [&](QModelIndex const& index) -> FileGroup {
            if (m_by == GroupBy::Location) {
                auto const folder = QFileInfo(files->filePath(index)).path();
                return { NameOfPlace(folder), int(places.indexOf(folder)), QFileInfo(folder).path() };
            }
            if (m_by >= GroupBy::Rating && m_by <= GroupBy::Genre) {
                auto const text = texts.value(files->filePath(index));
                return text.isEmpty() ? FileGroup { tr("Unspecified"), 1 } : FileGroup { text, 0 };
            }
            return GroupOf(m_by, files->fileName(index), files->isDir(index), files->size(index), files->lastModified(index), index.siblingAtColumn(FileModel::Type).data().toString(), today);
        };
        if (HasFolders() || IsFlat(m_by)) {
            all = FilesOfAll();
        } else {
            for (int row = 0; row < files->rowCount(rootIndex()); ++row)
                all << files->index(row, 0, rootIndex());
        }
        for (auto const& index : std::as_const(all)) {
            auto const what = describe(index);
            auto it = std::ranges::find_if(groups, [&](auto const& group) { return group.first.name == what.name && group.first.place == what.place; });
            if (it == groups.end())
                it = groups.insert(it, { what, {} });
            it->second << index;
        }
        std::ranges::stable_sort(groups, [](auto const& a, auto const& b) { return a.first.order != b.first.order ? a.first.order < b.first.order : a.first.name.localeAwareCompare(b.first.name) < 0; });
        if (m_descends)
            std::ranges::reverse(groups);
        for (auto const& [what, members] : groups) {
            Group group { what, {}, {} };
            for (auto const& index : members) {
                m_byFile.insert(index.internalId(), int(m_entries.size()));
                group.entries << int(m_entries.size());
                m_entries << Entry { index, {} };
            }
            m_groups << group;
        }
    }
    updateGeometries();
    viewport()->update();
}

void GroupedFiles::Arrange()
{
    auto const cell = m_icons ? m_iconCells->Now().cell : QSize(m_header->length(), s_rowHeight);
    int const columns = m_icons ? std::max(1, (viewport()->width() - s_iconsLeft) / cell.width()) : 1;
    int const left = m_icons ? s_iconsLeft : s_left;
    bool const hasHeadings = m_by != GroupBy::None && m_by != GroupBy::AllNames && m_by != GroupBy::Song;
    int y = m_icons ? 4 : hasHeadings ? 0 : 5;
    for (auto& group : m_groups) {
        bool const hasPlace = !group.what.place.isEmpty();
        if (hasPlace && &group != &m_groups.first())
            y += s_placeGap;
        group.heading = { 0, y, std::max(viewport()->width(), m_icons ? 0 : s_left + m_header->length()), hasHeadings ? s_heading + (hasPlace ? s_placeLine : 0) : 0 };
        y += group.heading.height();
        // While it slides, its files come from below the heading.
        bool const slides = !m_sliding.isEmpty() && KeyOf(group) == m_sliding;
        bool const isFolded = IsFolded(group) && !slides;
        int const height = (int(group.entries.size()) + columns - 1) / columns * cell.height();
        int const hidden = slides ? int(height * (1 - m_shown)) : 0;
        y -= hidden;
        for (int i = 0; i < group.entries.size(); ++i)
            m_entries[group.entries[i]].place = isFolded ? QRect() : QRect(left + i % columns * cell.width(), y + i / columns * cell.height(), cell.width(), cell.height());
        if (!isFolded)
            y += height;
    }
    m_size = { m_icons ? 0 : s_left + m_header->length() + 10, y + 6 };
    verticalScrollBar()->setRange(0, std::max(0, m_size.height() - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(m_icons ? std::max(20, cell.height() / 3) : 3 * s_rowHeight / 3);
    horizontalScrollBar()->setRange(0, std::max(0, m_size.width() - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
}

void GroupedFiles::updateGeometries()
{
    setViewportMargins(0, m_icons ? 0 : s_header, 0, 0);
    m_header->setVisible(!m_icons);
    m_header->setGeometry(s_left, 0, std::max(0, viewport()->width() - s_left), s_header);
    Arrange();
    QAbstractItemView::updateGeometries();
}

void GroupedFiles::resizeEvent(QResizeEvent* event)
{
    QAbstractItemView::resizeEvent(event);
    updateGeometries();
}

int GroupedFiles::horizontalOffset() const { return horizontalScrollBar()->value(); }
int GroupedFiles::verticalOffset() const { return verticalScrollBar()->value(); }

bool GroupedFiles::isIndexHidden(QModelIndex const& index) const
{
    int const entry = EntryOf(index);
    return entry < 0 || m_entries[entry].place.isEmpty();
}

QRect GroupedFiles::visualRect(QModelIndex const& index) const
{
    int const entry = EntryOf(index);
    if (entry < 0 || entry >= m_entries.size() || m_entries[entry].place.isEmpty())
        return {};
    auto place = m_entries[entry].place;
    if (!m_icons) {
        place.setLeft(s_left + m_header->sectionPosition(index.column()));
        place.setWidth(m_header->sectionSize(index.column()));
    }
    return place.translated(-Offset());
}

int GroupedFiles::EntryAt(QPoint point) const
{
    // They go down, so most can be left out.
    auto it = std::ranges::find_if(m_groups, [&](auto const& group) { return group.heading.top() + group.heading.height() > point.y(); });
    if (it == m_groups.begin())
        return -1;
    auto const& group = *std::prev(it);
    if (IsFolded(group))
        return -1;
    auto const found = std::ranges::find_if(group.entries, [&](int entry) { return m_entries[entry].place.contains(point); });
    return found == group.entries.end() ? -1 : *found;
}

int GroupedFiles::GroupAt(QPoint point) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups[i].heading.contains(point + Offset()))
            return i;
    }
    return -1;
}

QModelIndex GroupedFiles::indexAt(QPoint const& point) const
{
    int const entry = EntryAt(point + Offset());
    if (entry < 0)
        return {};
    QModelIndex const index = m_entries[entry].index;
    int const column = m_icons ? 0 : m_header->logicalIndexAt(point.x() - s_left);
    return column > 0 ? index.siblingAtColumn(column) : index;
}

void GroupedFiles::scrollTo(QModelIndex const& index, ScrollHint hint)
{
    int const entry = EntryOf(index);
    if (entry < 0 || m_entries[entry].place.isEmpty())
        return;
    auto const place = m_entries[entry].place;
    auto* bar = verticalScrollBar();
    if (hint == PositionAtCenter)
        bar->setValue(place.center().y() - viewport()->height() / 2);
    else if (place.top() < bar->value() || hint == PositionAtTop)
        bar->setValue(place.top() - (place.top() == m_entries.first().place.top() ? s_heading : 0));
    else if (place.bottom() >= bar->value() + viewport()->height() || hint == PositionAtBottom)
        bar->setValue(place.bottom() + 1 - viewport()->height());
}

QModelIndex GroupedFiles::moveCursor(CursorAction action, Qt::KeyboardModifiers)
{
    QList<int> seen;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (!m_entries[i].place.isEmpty())
            seen << i;
    }
    if (seen.isEmpty())
        return {};
    auto const now = seen.indexOf(EntryOf(currentIndex()));
    if (now < 0)
        return m_entries[seen.first()].index;
    auto const place = m_entries[seen[now]].place;
    // The nearest one in the row that begins there
    auto const vertically = [&](int distance) {
        int best = seen[now];
        int least = INT_MAX;
        for (int const i : std::as_const(seen)) {
            auto const& other = m_entries[i].place;
            int const way = (other.top() - place.top()) * (distance < 0 ? -1 : 1);
            if (way <= 0)
                continue;
            int const off = std::abs(way - std::abs(distance)) * 4 + std::abs(other.left() - place.left());
            if (off < least) {
                least = off;
                best = i;
            }
        }
        return m_entries[best].index;
    };
    int const page = std::max(place.height(), viewport()->height() - place.height());
    switch (action) {
    case MoveUp:
        return m_icons ? vertically(-place.height()) : m_entries[seen[std::max<qsizetype>(0, now - 1)]].index;
    case MoveDown:
        return m_icons ? vertically(place.height()) : m_entries[seen[std::min<qsizetype>(seen.size() - 1, now + 1)]].index;
    case MoveLeft:
    case MovePrevious:
        return m_entries[seen[std::max<qsizetype>(0, now - 1)]].index;
    case MoveRight:
    case MoveNext:
        return m_entries[seen[std::min<qsizetype>(seen.size() - 1, now + 1)]].index;
    case MoveHome:
        return m_entries[seen.first()].index;
    case MoveEnd:
        return m_entries[seen.last()].index;
    case MovePageUp:
        return vertically(-page);
    case MovePageDown:
        return vertically(page);
    }
    return currentIndex();
}

void GroupedFiles::setSelection(QRect const& rect, QItemSelectionModel::SelectionFlags flags)
{
    auto const area = rect.normalized().translated(Offset());
    QItemSelection selection;
    for (auto const& entry : std::as_const(m_entries)) {
        if (!entry.place.isEmpty() && entry.place.intersects(area))
            selection.select(entry.index, entry.index);
    }
    selectionModel()->select(selection, flags | QItemSelectionModel::Rows);
}

QRegion GroupedFiles::visualRegionForSelection(QItemSelection const&) const { return viewport()->rect(); }

void GroupedFiles::dataChanged(QModelIndex const& first, QModelIndex const& last, QList<int> const& roles)
{
    QAbstractItemView::dataChanged(first, last, roles);
    // It may belong to another group now.
    if (isVisible() && !m_rebuild.isActive())
        m_rebuild.start(200);
}

void GroupedFiles::SelectGroup(int number, bool adds)
{
    QItemSelection selection;
    for (int const entry : m_groups[number].entries)
        selection.select(m_entries[entry].index, m_entries[entry].index);
    selectionModel()->select(selection, (adds ? QItemSelectionModel::Select : QItemSelectionModel::ClearAndSelect) | QItemSelectionModel::Rows);
}

void GroupedFiles::Fold(int number)
{
    auto const name = KeyOf(m_groups[number]);
    if (!m_folded.removeOne(name))
        m_folded << name;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("Appearance", "AnimateControls").value_or(true)) {
        m_sliding = name;
        m_shown = m_folded.contains(name) ? 1 : s_firstSeen;
        m_slideTime.start();
        m_slides.start();
    }
    Arrange();
    viewport()->update();
}

void GroupedFiles::FoldAll(bool folds)
{
    m_folded.clear();
    for (auto const& group : std::as_const(m_groups)) {
        if (folds)
            m_folded << KeyOf(group);
    }
    Arrange();
    viewport()->update();
}

bool GroupedFiles::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave) {
        int const group = event->type() == QEvent::HoverLeave ? -1 : GroupAt(static_cast<QHoverEvent*>(event)->position().toPoint());
        if (std::exchange(m_hoveredGroup, group) != group || !m_icons)
            viewport()->update();
    }
    if (event->type() == QEvent::ContextMenu) {
        auto const* asked = static_cast<QContextMenuEvent*>(event);
        if (int const group = asked->reason() == QContextMenuEvent::Mouse ? GroupAt(asked->pos()) : -1; group >= 0) {
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            auto const name = KeyOf(m_groups[group]);
            bool const isFolded = IsFolded(m_groups[group]);
            menu->setDefaultAction(menu->addAction(isFolded ? tr("Expand group") : tr("Collapse group"), this, [this, name] {
                for (int i = 0; i < m_groups.size(); ++i) {
                    if (KeyOf(m_groups[i]) == name) {
                        Fold(i);
                        return;
                    }
                }
            }));
            menu->addSeparator();
            menu->addAction(tr("Expand all groups"), this, [this] { FoldAll(false); });
            menu->addAction(tr("Collapse all groups"), this, [this] { FoldAll(true); });
            menu->popup(asked->globalPos());
            return true;
        }
    }
    return QAbstractItemView::viewportEvent(event);
}

void GroupedFiles::mousePressEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    if (int const group = GroupAt(point); group >= 0) {
        if (event->button() == Qt::LeftButton && point.x() + horizontalOffset() < 19)
            Fold(group);
        else if (event->button() == Qt::LeftButton) {
            // As in the original, a double click must not select anything first.
            m_clicked = group;
            m_adds = event->modifiers() & Qt::ControlModifier;
            m_choose.start(QApplication::doubleClickInterval());
        }
        return;
    }
    QAbstractItemView::mousePressEvent(event);
    if (event->button() == Qt::LeftButton && !indexAt(point).isValid()) {
        bool const adds = event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
        m_band = Band { point + Offset(), point + Offset(), false, adds ? selectionModel()->selection() : QItemSelection() };
        if (!adds)
            selectionModel()->clearSelection();
    }
}

void GroupedFiles::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (int const group = GroupAt(event->position().toPoint()); group >= 0) {
        m_choose.stop();
        m_clicked = -1;
        Fold(group);
        return;
    }
    QAbstractItemView::mouseDoubleClickEvent(event);
}

void GroupedFiles::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_band || !(event->buttons() & Qt::LeftButton)) {
        QAbstractItemView::mouseMoveEvent(event);
        return;
    }
    m_band->to = event->position().toPoint() + Offset();
    if (!m_band->isVisible && (m_band->to - m_band->from).manhattanLength() < QApplication::startDragDistance())
        return;
    m_band->isVisible = true;
    auto selection = m_band->before;
    auto const area = QRect(m_band->from, m_band->to).normalized();
    for (auto const& entry : std::as_const(m_entries)) {
        if (!entry.place.isEmpty() && entry.place.intersects(area))
            selection.merge({ entry.index, entry.index }, QItemSelectionModel::Select);
    }
    selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    int const y = event->position().toPoint().y();
    if (y < 0 || y >= viewport()->height())
        verticalScrollBar()->setValue(verticalScrollBar()->value() + (y < 0 ? -s_rowHeight : s_rowHeight));
    viewport()->update();
}

void GroupedFiles::mouseReleaseEvent(QMouseEvent* event)
{
    if (std::exchange(m_band, std::nullopt))
        viewport()->update();
    QAbstractItemView::mouseReleaseEvent(event);
}

void GroupedFiles::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    painter.fillRect(event->rect(), palette().base());
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    auto const offset = Offset();
    auto const seen = event->rect().translated(offset);
    auto large = font();
    large.setPixelSize(15);
    auto const pointer = viewport()->mapFromGlobal(QCursor::pos());
    int const hovered = viewport()->underMouse() && !m_band ? EntryAt(pointer + offset) : -1;
    for (int number = 0; number < m_groups.size(); ++number) {
        auto const& group = m_groups[number];
        if (group.heading.top() > seen.bottom())
            break;
        if (group.heading.height() > 0 && group.heading.intersects(seen)) {
            auto const area = group.heading.translated(-offset);
            int const middle = area.y() + 16;
            if (skin && (number == m_hoveredGroup || number == m_clicked))
                DrawVistaSelection(painter, area.adjusted(2, 2, -6, -4), false, true, true);
            char const* const button = IsFolded(group) ? "itemsview::listview.expandbutton" : "itemsview::listview.collapsebutton";
            int const state = number == m_hoveredGroup && pointer.x() < 19 ? 1 : 0;
            if (skin && skin->Has(button)) {
                auto const size = skin->SizeOf(button);
                skin->Draw(canvas, { area.x() + 12 - size.width / 2, middle - size.height / 2, size.width, size.height }, button, state);
            } else {
                for (int row = 0; row < 5; ++row)
                    painter.fillRect(IsFolded(group) ? QRect(area.x() + 9 + row, middle - 5 + row, 1, 9 - 2 * row) : QRect(area.x() + 8 + row, middle - 2 + row, 9 - 2 * row, 1), QColor(38, 38, 38));
            }
            painter.setFont(large);
            painter.setPen(skin ? QColor(30, 50, 135) : palette().color(QPalette::Text));
            auto const text = tr("%1 (%2)").arg(group.what.name).arg(group.entries.size());
            painter.drawText(QRect(area.x() + 22, middle - 12, area.width(), 24), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
            int const from = area.x() + 22 + painter.fontMetrics().horizontalAdvance(text) + 6;
            painter.fillRect(from, middle, viewport()->width() - 8 - from, 1, QColor(226, 226, 226));
            if (!group.what.place.isEmpty()) {
                painter.setFont(font());
                painter.drawText(QRect(area.x() + 22, middle + 9, area.width() - 30, 18), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, group.what.place);
            }
        }
        bool const slides = !m_sliding.isEmpty() && KeyOf(group) == m_sliding;
        if (IsFolded(group) && !slides)
            continue;
        painter.setFont(font());
        painter.save();
        if (slides)
            painter.setClipRect(QRect(0, group.heading.bottom() + 1 - offset.y(), viewport()->width(), viewport()->height()), Qt::IntersectClip);
        for (int const number : group.entries) {
            auto const& entry = m_entries[number];
            if (!entry.index.isValid() || !entry.place.intersects(seen.adjusted(-400, 0, 400, 0)))
                continue;
            QStyleOptionViewItem option;
            initViewItemOption(&option);
            option.rect = entry.place.translated(-offset);
            option.state &= ~(QStyle::State_MouseOver | QStyle::State_Selected | QStyle::State_HasFocus);
            bool const isSelected = selectionModel()->isSelected(entry.index);
            bool const isHovered = number == hovered;
            option.state.setFlag(QStyle::State_Active, hasFocus());
            if (m_icons) {
                option.state.setFlag(QStyle::State_Selected, isSelected);
                option.state.setFlag(QStyle::State_MouseOver, isHovered);
                m_iconCells->paint(&painter, option, entry.index);
                continue;
            }
            if (IsClassicExplorer()) {
                if (isSelected)
                    painter.fillRect(option.rect, option.palette.color(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
            } else {
                DrawVistaSelection(painter, option.rect.adjusted(3, 0, -3, 0), isSelected, isHovered, hasFocus());
                option.palette.setColor(QPalette::HighlightedText, Qt::black);
            }
            option.state.setFlag(QStyle::State_Selected, isSelected);
            for (int column = 0; column < m_header->count(); ++column) {
                auto const index = QModelIndex(entry.index).siblingAtColumn(column);
                option.rect = visualRect(index);
                if (!option.rect.isEmpty())
                    m_cells->paint(&painter, option, index);
            }
        }
        painter.restore();
    }
    if (m_band && m_band->isVisible) {
        QStyleOptionRubberBand option;
        option.initFrom(viewport());
        option.rect = QRect(m_band->from, m_band->to).normalized().translated(-offset);
        option.shape = QRubberBand::Rectangle;
        style()->drawControl(QStyle::CE_RubberBand, &option, &painter, viewport());
    }
}

}
