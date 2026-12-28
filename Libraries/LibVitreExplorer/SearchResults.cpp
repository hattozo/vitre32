// SPDX-License-Identifier: BSD-2-Clause
#include "SearchResults.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QHeaderView>
#include <QLocale>
#include <QMimeData>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include <thread>
#include <utility>

namespace Vitre {

static constexpr int s_most = 5000; // more than anyone reads

SearchResults::SearchResults()
{
    bool const isXp = XdgPaths::Edition() == "XP";
    setHeaderLabels({ tr("Name"), isXp ? tr("In Folder") : tr("Folder"), isXp ? tr("Date Modified") : tr("Date modified"), tr("Size") });
    setRootIsDecorated(false);
    setIndentation(0);
    setUniformRowHeights(true);
    setSelectionMode(ExtendedSelection);
    setAllColumnsShowFocus(true);
    setIconSize({ 16, 16 });
    setDragEnabled(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    header()->setStretchLastSection(false);
    header()->resizeSection(0, 190);
    header()->resizeSection(1, 220);
    header()->resizeSection(2, 130);
    connect(this, &QTreeWidget::itemSelectionChanged, this, &SearchResults::Changed);
    connect(this, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem const* item) { Q_EMIT Wanted(item->data(0, Qt::UserRole).toString()); });
}

SearchResults::~SearchResults() { Stop(); }

void SearchResults::Stop()
{
    if (m_stopped)
        *m_stopped = true;
    if (m_index)
        m_index->Close();
}

QStringList SearchResults::Selection() const
{
    QStringList paths;
    for (auto const* item : selectedItems())
        paths << item->data(0, Qt::UserRole).toString();
    return paths;
}

void SearchResults::Start(QStringList const& directories, QString const& name)
{
    Stop();
    clear();
    m_stopped = std::make_shared<std::atomic<bool>>(false);
    m_directories = directories;
    m_name = name;
    m_rest.clear();
    if (!FileIndex::IsPossible() || directories.isEmpty()) {
        LookThrough(directories);
        return;
    }
    if (!m_index) {
        m_index = new FileIndex(this);
        connect(m_index, &FileIndex::Found, this, &SearchResults::Heard);
        connect(m_index, &FileIndex::RowsCame, this, [this](quint32, QList<Index::Row> const& rows) { Take(rows); });
        connect(m_index, &FileIndex::Failed, this, [this] {
            if (IsRunning())
                LookThrough(std::exchange(m_directories, {}));
        });
    }
    AskNext();
}

// One folder after another; there is more than one only in libraries.
void SearchResults::AskNext()
{
    if (m_directories.isEmpty() || topLevelItemCount() + m_rest.size() >= s_most) {
        m_index->Close();
        ShowSome();
        return;
    }
    m_index->Search({ m_name, FileIndex::Options::NoHidden, Index::Sort::Best, false, QFileInfo(m_directories.first()).canonicalFilePath() });
}

void SearchResults::Heard(FileIndex::Result const& result)
{
    if (!IsRunning() || m_directories.isEmpty())
        return;
    if (!result.isCovered) {
        // On a disk that it doesn't know, or it is still at its first look.
        m_index->Close();
        LookThrough(std::exchange(m_directories, {}));
        return;
    }
    m_wanted = quint32(std::min<quint64>(result.count, quint64(s_most)));
    m_taken = 0;
    Take(result.rows);
}

void SearchResults::Take(QList<Index::Row> const& rows)
{
    if (!IsRunning() || m_directories.isEmpty())
        return;
    for (auto const& row : rows)
        m_rest << QFile::decodeName(row.path.c_str());
    m_taken += quint32(rows.size());
    if (!rows.isEmpty() && m_taken < m_wanted) {
        m_index->AskForRows(m_taken, Index::MostRows);
    } else {
        m_directories.removeFirst();
        AskNext();
    }
    ShowSome();
}

// Icons and dates have to come from the disk, so a few at a time keep the window alive.
void SearchResults::ShowSome()
{
    if (!IsRunning())
        return;
    if (!m_rest.isEmpty()) {
        auto const count = std::min<qsizetype>(m_rest.size(), 150);
        auto const some = m_rest.first(count);
        m_rest.remove(0, count);
        Found(some);
    }
    if (m_rest.isEmpty() && m_directories.isEmpty()) {
        *m_stopped = true;
        Q_EMIT Changed();
    } else if (!m_rest.isEmpty() && !m_showsMore) {
        m_showsMore = true;
        QTimer::singleShot(0, this, [this] {
            m_showsMore = false;
            ShowSome();
        });
    }
}

void SearchResults::LookThrough(QStringList const& directories)
{
    auto const stopped = m_stopped;
    auto const name = m_name;
    m_directories.clear();
    bool const hasWildcard = name.contains(QLatin1Char('*')) || name.contains(QLatin1Char('?'));
    QRegularExpression const pattern(hasWildcard ? QRegularExpression::wildcardToRegularExpression(name) : QRegularExpression::escape(name), QRegularExpression::CaseInsensitiveOption);
    std::thread([self = QPointer<SearchResults>(this), stopped, directories, pattern] {
        QStringList found;
        QElapsedTimer sinceLast;
        sinceLast.start();
        int count = 0;
        auto const send = [&](bool isLast) {
            QMetaObject::invokeMethod(qApp, [self, stopped, isLast, paths = std::exchange(found, {})] {
                if (!self || *stopped)
                    return;
                if (isLast)
                    *stopped = true;
                self->Found(paths);
            });
            sinceLast.restart();
        };
        // Links are not followed, or this might never end. What is in this folder
        // comes before what is deeper.
        auto waiting = directories;
        while (!waiting.isEmpty() && !*stopped && count < s_most) {
            QDirIterator it(waiting.takeFirst(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System);
            while (it.hasNext() && !*stopped && count < s_most) {
                auto const file = it.nextFileInfo();
                if (file.isDir() && !file.isSymLink())
                    waiting << file.filePath();
                if (pattern.match(file.fileName()).hasMatch()) {
                    found << file.filePath();
                    ++count;
                }
                if (!found.isEmpty() && (found.size() >= 100 || sinceLast.elapsed() > 150))
                    send(false);
            }
        }
        send(true);
    }).detach();
}

// Whether a file has these letters. It is read in parts, and what looks like a program
// counts, too, as in Windows.
static bool Contains(QString const& path, QByteArray const& text, bool isCaseSensitive, std::atomic<bool> const& stopped)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray part;
    while (!file.atEnd() && !stopped) {
        auto next = file.read(1 << 20);
        if (next.isEmpty())
            break;
        part = part.right(text.size() - 1) + (isCaseSensitive ? next : next.toLower());
        if (part.contains(text))
            return true;
    }
    return false;
}

void SearchResults::Start(SearchCriteria const& wanted)
{
    Stop();
    clear();
    auto const stopped = m_stopped = std::make_shared<std::atomic<bool>>(false);
    m_directories.clear();
    m_rest.clear();
    std::thread([self = QPointer<SearchResults>(this), stopped, wanted] {
        bool const hasWildcard = wanted.name.contains(QLatin1Char('*')) || wanted.name.contains(QLatin1Char('?'));
        auto const options = wanted.isCaseSensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption;
        QRegularExpression const pattern(hasWildcard ? QRegularExpression::wildcardToRegularExpression(wanted.name) : QRegularExpression::escape(wanted.name), options);
        auto const text = wanted.isCaseSensitive ? wanted.text.toUtf8() : wanted.text.toUtf8().toLower();
        auto const fits = [&](QFileInfo const& file) {
            bool const isPlain = !wanted.text.isEmpty() || !wanted.endings.isEmpty() || wanted.atLeast >= 0 || wanted.atMost >= 0;
            if (!pattern.match(file.fileName()).hasMatch() || (isPlain && !file.isFile()))
                return false;
            if (!wanted.endings.isEmpty() && !wanted.endings.contains(QLatin1Char('.') + file.suffix().toLower()))
                return false;
            if ((wanted.atLeast >= 0 && file.size() < wanted.atLeast) || (wanted.atMost >= 0 && file.size() > wanted.atMost))
                return false;
            if (wanted.from.isValid() || wanted.to.isValid()) {
                auto const time = wanted.date == SearchCriteria::Date::Created ? file.birthTime() : wanted.date == SearchCriteria::Date::Accessed ? file.lastRead() : file.lastModified();
                if (!time.isValid() || (wanted.from.isValid() && time < wanted.from) || (wanted.to.isValid() && time > wanted.to))
                    return false;
            }
            return text.isEmpty() || Contains(file.filePath(), text, wanted.isCaseSensitive, *stopped);
        };
        QStringList found;
        QElapsedTimer sinceLast, sinceTold;
        sinceLast.start();
        sinceTold.start();
        int count = 0;
        auto const send = [&](bool isLast) {
            QMetaObject::invokeMethod(qApp, [self, stopped, isLast, paths = std::exchange(found, {})] {
                if (!self || *stopped)
                    return;
                if (isLast)
                    *stopped = true;
                self->Found(paths);
            });
            sinceLast.restart();
        };
        auto filter = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (wanted.withHidden)
            filter |= QDir::Hidden | QDir::System;
        auto waiting = wanted.directories;
        while (!waiting.isEmpty() && !*stopped && count < s_most) {
            auto const directory = waiting.takeFirst();
            // These are no files, and never end.
            if (directory == QLatin1String("/proc") || directory == QLatin1String("/sys"))
                continue;
            if (sinceTold.elapsed() > 100) {
                sinceTold.restart();
                QMetaObject::invokeMethod(qApp, [self, stopped, directory] {
                    if (self && !*stopped)
                        Q_EMIT self->LookingIn(directory);
                });
            }
            QDirIterator it(directory, filter);
            while (it.hasNext() && !*stopped && count < s_most) {
                auto const file = it.nextFileInfo();
                if (wanted.withFoldersBelow && file.isDir() && !file.isSymLink())
                    waiting << file.filePath();
                if (fits(file)) {
                    found << file.filePath();
                    ++count;
                }
                if (!found.isEmpty() && (found.size() >= 100 || sinceLast.elapsed() > 150))
                    send(false);
            }
        }
        send(true);
    }).detach();
}

void SearchResults::Found(QStringList const& paths)
{
    QList<QTreeWidgetItem*> items;
    for (auto const& path : paths) {
        QFileInfo const file(path);
        if (!file.exists() && !file.isSymLink())
            continue; // since the service has looked
        auto* item = new QTreeWidgetItem({ file.fileName(), file.path(), ShortDateTime(file.lastModified()), file.isDir() ? QString() : HumanSize(file.size()) });
        item->setIcon(0, Launcher::IconForFile(file));
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(0, Qt::UserRole, path);
        items << item;
    }
    addTopLevelItems(items);
    Q_EMIT Changed();
}

void SearchResults::drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    if (!XdgPaths::IsSince("Vista")) {
        QTreeWidget::drawRow(painter, option, index);
        return;
    }
    bool const isHovered = option.rect.contains(viewport()->mapFromGlobal(QCursor::pos())) && underMouse();
    bool const isClassic = IsClassicExplorer();
    auto text = QColor(Qt::black);
    if (isClassic)
        text = DrawClassicSelection(*painter, option.rect, selectionModel()->isSelected(index), hasFocus());
    else
        DrawVistaSelection(*painter, option.rect.adjusted(1, 0, -1, 0), selectionModel()->isSelected(index), isHovered, hasFocus());
    auto cells = option;
    cells.palette.setColor(QPalette::Highlight, Qt::transparent); // painted already
    cells.palette.setColor(QPalette::HighlightedText, isClassic ? text : cells.palette.color(QPalette::Text));
    QTreeWidget::drawRow(painter, cells, index);
}

QStringList SearchResults::mimeTypes() const { return { QStringLiteral("text/uri-list") }; }

QMimeData* SearchResults::mimeData(QList<QTreeWidgetItem*> const& items) const
{
    QList<QUrl> urls;
    for (auto const* item : items)
        urls << QUrl::fromLocalFile(item->data(0, Qt::UserRole).toString());
    auto* data = new QMimeData;
    data->setUrls(urls);
    return data;
}

}
