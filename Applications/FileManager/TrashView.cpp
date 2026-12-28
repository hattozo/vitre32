// SPDX-License-Identifier: BSD-2-Clause
#include "TrashView.h"

#include "FileTransfer.h"
#include "VistaBars.h"
#include "VistaDialogs.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/RootFiles.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileSystemWatcher>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QProgressDialog>
#include <QThread>
#include <QTimer>

#include <atomic>

namespace Vitre {

static constexpr int s_indexRole = Qt::UserRole;

namespace {

// Sorts by what is behind the text.
class Row final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(QTreeWidgetItem const& other) const override
    {
        int const column = treeWidget()->sortColumn();
        auto const mine = data(column, Qt::UserRole + 1);
        auto const others = other.data(column, Qt::UserRole + 1);
        if (mine.isValid() && others.isValid())
            return QVariant::compare(mine, others) == QPartialOrdering::Less;
        return text(column).localeAwareCompare(other.text(column)) < 0;
    }
};

}

TrashView::TrashView()
    : m_watcher(new QFileSystemWatcher(this))
{
    setObjectName(QStringLiteral("trash"));
    setHeaderLabels({ tr("Name"), tr("Original Location"), tr("Date Deleted"), tr("Type"), tr("Size") });
    headerItem()->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
    header()->setStretchLastSection(false);
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setIconSize({ 16, 16 });
    setSelectionMode(ExtendedSelection);
    setSortingEnabled(true);
    sortByColumn(0, Qt::AscendingOrder);
    int column = 0;
    for (int const width : { 120, 120, 120, 120, 96 })
        setColumnWidth(column++, width);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QTreeWidget::itemSelectionChanged, this, &TrashView::Changed);
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(100);
    connect(timer, &QTimer::timeout, this, &TrashView::Load);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, timer, qOverload<>(&QTimer::start));
    Load();
}

void TrashView::Load()
{
    // These may appear later, with the first file.
    for (auto const& trash : TrashCan::Directories()) {
        for (auto const& path : { trash, trash + QStringLiteral("/files") }) {
            if (QFileInfo(path).isDir() && !m_watcher->directories().contains(path))
                m_watcher->addPath(path);
        }
    }
    QStringList selected;
    for (auto const& item : Selection())
        selected << item.path;
    m_items = TrashCan::Items();
    blockSignals(true);
    clear();
    m_size = 0;
    QLocale const locale;
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        QFileInfo const original(item.original);
        QFileInfo const file(item.path);
        auto* row = new Row(this);
        row->setText(0, item.original.isEmpty() ? file.fileName() : original.fileName());
        row->setIcon(0, Launcher::IconForFile(file));
        row->setData(0, s_indexRole, i);
        row->setText(1, item.original.isEmpty() ? QString() : original.path());
        row->setText(2, locale.toString(item.deleted, QLocale::ShortFormat));
        row->setData(2, Qt::UserRole + 1, item.deleted);
        row->setText(3, TypeOf(item));
        bool const isFolder = file.isDir();
        row->setText(4, isFolder ? QString() : HumanSize(file.size()));
        row->setData(4, Qt::UserRole + 1, isFolder ? -1 : file.size());
        row->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
        m_size += isFolder ? 0 : file.size();
        row->setSelected(selected.contains(item.path));
    }
    blockSignals(false);
    Q_EMIT Changed();
}

QString TrashView::TypeOf(TrashCan::Item const& item)
{
    QFileInfo const file(item.path);
    return file.isDir() && !file.isSymLink() ? FolderType() : QMimeDatabase().mimeTypeForFile(item.original.isEmpty() ? item.path : item.original, QMimeDatabase::MatchExtension).comment();
}

QList<TrashCan::Item> TrashView::Selection() const
{
    QList<TrashCan::Item> items;
    for (auto const* row : selectedItems())
        items << m_items.at(row->data(0, s_indexRole).toInt());
    return items;
}

void TrashView::Restore(QList<TrashCan::Item> const& items)
{
    QStringList errors;
    RootFiles root(this, tr("put files back where they were"));
    for (auto const& item : items) {
        if (auto const error = TrashCan::Restore(item, &root); !error.trimmed().isEmpty())
            errors << error;
    }
    Load();
    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Restore"), errors.mid(0, 10).join(QLatin1Char('\n')));
}

void TrashView::DeleteSelected()
{
    auto const items = Selection();
    if (items.isEmpty())
        return;
    if (HasVistaExplorer()) {
        if (Confirm(items, this))
            Delete(items, this);
        return;
    }
    auto const question = items.size() == 1
        ? tr("Do you want to delete \"%1\" permanently? This can't be undone.").arg(QFileInfo(items.first().original).fileName())
        : tr("Do you want to delete these %1 items permanently? This can't be undone.").arg(items.size());
    if (QMessageBox::warning(this, tr("Delete Permanently"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        Delete(items, this);
}

void TrashView::Empty(QWidget* parent)
{
    auto const items = TrashCan::Items();
    if (items.isEmpty())
        return;
    if (HasVistaExplorer()) {
        if (Confirm(items, parent)) {
            Delete(items, parent);
            Sound::Play("EmptyRecycleBin");
        }
        return;
    }
    if (QMessageBox::warning(parent, tr("Confirm Multiple File Delete"), tr("Are you sure you want to delete these %1 items? This can't be undone.").arg(items.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        == QMessageBox::Yes) {
        Delete(items, parent);
        Sound::Play("EmptyRecycleBin");
    }
}

// The same questions as for all other files
bool TrashView::Confirm(QList<TrashCan::Item> const& items, QWidget* parent)
{
    QStringList files;
    for (auto const& item : items)
        files << item.path;
    return ConfirmDelete(parent, files, true, items.size() == 1 ? QFileInfo(items.first().original.isEmpty() ? items.first().path : items.first().original).fileName() : QString());
}

// As the window since Windows Vista tells it. What needs the password is left.
QList<TrashCan::Item> TrashView::DeleteWithProgress(QList<TrashCan::Item> const& items, QStringList& errors)
{
    QList<TrashCan::Item> others;
    TransferDialog dialog(TransferDialog::Action::Delete, TrashPlace);
    dialog.Run([&] {
        TransferDialog::Progress now;
        QElapsedTimer sinceUpdate;
        auto const tell = [&] {
            if (sinceUpdate.isValid() && sinceUpdate.elapsed() < 50)
                return;
            sinceUpdate.start();
            QMetaObject::invokeMethod(&dialog, [&dialog, now] { dialog.SetProgress(now); }, Qt::QueuedConnection);
        };
        for (auto const& item : items) {
            FileTransfer::ForEach(item.path, [&](QFileInfo const& file) {
                now.total = ++now.allItems;
                now.bytes += file.isDir() || file.isSymLink() ? 0 : file.size();
                tell();
                return !dialog.IsCanceled();
            });
        }
        for (auto const& item : items) {
            if (dialog.IsCanceled())
                return;
            if (RootFiles::IsNeededFor(item.path)) {
                others << item;
                continue;
            }
            auto error = FileTransfer::Remove(item.path, [&](QString const& file) {
                now.file = file;
                now.done = ++now.items;
                tell();
                return !dialog.IsCanceled();
            });
            // What it says about the file, if nothing is left of that
            if (error.isEmpty() && !dialog.IsCanceled())
                error = TrashCan::Delete(item);
            if (!error.isEmpty())
                errors << error;
        }
    });
    return dialog.IsCanceled() ? QList<TrashCan::Item> {} : others;
}

void TrashView::Delete(QList<TrashCan::Item> const& items, QWidget* parent)
{
    auto const finish = [parent](QList<TrashCan::Item> const& others, QStringList errors) {
        if (!others.isEmpty()) {
            RootFiles root(parent, tr("delete files that are not yours"));
            for (auto const& item : others) {
                if (auto const error = TrashCan::Delete(item, &root); !error.trimmed().isEmpty())
                    errors << error;
            }
        }
        if (!errors.isEmpty())
            QMessageBox::warning(parent, tr("Recycle Bin"), errors.mid(0, 10).join(QLatin1Char('\n')));
    };
    if (HasVistaExplorer()) {
        QStringList errors;
        auto const others = DeleteWithProgress(items, errors);
        finish(others, errors);
        return;
    }
    QProgressDialog progress(tr("Deleting..."), tr("Cancel"), 0, int(items.size()), parent);
    progress.setWindowTitle(tr("Recycle Bin"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    // Those of others wait until the end, as they need the password.
    QList<TrashCan::Item> others;
    QStringList errors; // only of the thread, until it ends
    std::atomic<int> done { 0 };
    std::atomic<bool> cancelled { false };
    std::unique_ptr<QThread> const thread(QThread::create([&] {
        for (auto const& item : items) {
            if (cancelled)
                break;
            if (RootFiles::IsNeededFor(item.path))
                others << item;
            else if (auto const error = TrashCan::Delete(item); !error.isEmpty())
                errors << error;
            ++done;
        }
    }));
    QEventLoop loop;
    connect(thread.get(), &QThread::finished, &loop, &QEventLoop::quit);
    connect(&progress, &QProgressDialog::canceled, &loop, [&cancelled] { cancelled = true; });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &loop, [&] { progress.setValue(done); });
    timer.start(100);
    thread->start();
    loop.exec();
    thread->wait();
    progress.reset();
    finish(cancelled ? QList<TrashCan::Item> {} : others, errors);
}

}
