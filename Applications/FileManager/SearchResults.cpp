// SPDX-License-Identifier: BSD-2-Clause
#include "SearchResults.h"

#include "VistaBars.h"
#include "VistaViews.h"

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
#include <QUrl>

#include <thread>
#include <utility>

namespace Vitre {

static constexpr int s_most = 5000; // more than anyone reads

SearchResults::SearchResults()
{
    setHeaderLabels({ tr("Name"), tr("Folder"), tr("Date modified"), tr("Size") });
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
    auto const stopped = m_stopped = std::make_shared<std::atomic<bool>>(false);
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

void SearchResults::Found(QStringList const& paths)
{
    QList<QTreeWidgetItem*> items;
    for (auto const& path : paths) {
        QFileInfo const file(path);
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
