// SPDX-License-Identifier: BSD-2-Clause
#include "TrashWindow.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QEventLoop>
#include <QFileSystemWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>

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

TrashWindow::TrashWindow()
    : m_list(new QTreeWidget)
    , m_status(new QLabel)
    , m_watcher(new QFileSystemWatcher(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Recycle Bin"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("user-trash")));
    resize(640, 400);

    m_list->setHeaderLabels({ tr("Name"), tr("Original Location"), tr("Deleted"), tr("Size") });
    m_list->headerItem()->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setIconSize({ 16, 16 });
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setSortingEnabled(true);
    m_list->sortByColumn(2, Qt::DescendingOrder);
    m_list->setColumnWidth(0, 180);
    m_list->setColumnWidth(1, 230);
    m_list->setColumnWidth(2, 120);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    setCentralWidget(m_list);
    statusBar()->addWidget(m_status, 1);

    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, void (TrashWindow::*slot)()) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };
    m_restore = make(tr("&Restore"), "edit-undo", QKeySequence(Qt::CTRL | Qt::Key_R), &TrashWindow::Restore);
    m_delete = make(tr("&Delete Permanently..."), "edit-delete", QKeySequence(Qt::Key_Delete), &TrashWindow::DeleteSelected);
    m_empty = new QAction(QIcon::fromTheme(QStringLiteral("user-trash")), tr("Empty Recycle &Bin"), this);
    connect(m_empty, &QAction::triggered, this, [this] { Empty(this); });

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addActions({ m_restore, m_delete });
    file->addSeparator();
    file->addAction(m_empty);
    file->addSeparator();
    auto* quit = file->addAction(tr("&Quit"), this, &QWidget::close);
    quit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    auto* all = edit->addAction(QIcon::fromTheme(QStringLiteral("edit-select-all")), tr("Select &All"), m_list, &QTreeWidget::selectAll);
    all->setShortcut(QKeySequence::SelectAll);
    AddHelpMenu(*this, tr("File Manager"));

    auto* tools = addToolBar(tr("Tools"));
    tools->setMovable(false);
    tools->setIconSize({ 16, 16 });
    tools->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    tools->addActions({ m_restore, m_delete });
    tools->addSeparator();
    tools->addAction(m_empty);
    setContextMenuPolicy(Qt::NoContextMenu);

    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &TrashWindow::UpdateActions);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (m_list->itemAt(position))
            menu->addActions({ m_restore, m_delete });
        else
            menu->addAction(m_empty);
        menu->popup(m_list->viewport()->mapToGlobal(position));
    });
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(100);
    connect(timer, &QTimer::timeout, this, &TrashWindow::Load);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, timer, qOverload<>(&QTimer::start));
    Load();
}

void TrashWindow::Load()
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
    m_list->clear();
    QLocale const locale;
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        QFileInfo const original(item.original);
        QFileInfo const file(item.path);
        auto* row = new Row(m_list);
        row->setText(0, item.original.isEmpty() ? file.fileName() : original.fileName());
        row->setIcon(0, Launcher::IconForFile(file));
        row->setData(0, s_indexRole, i);
        row->setText(1, item.original.isEmpty() ? QString() : original.path());
        row->setText(2, locale.toString(item.deleted, QLocale::ShortFormat));
        row->setData(2, Qt::UserRole + 1, item.deleted);
        row->setText(3, file.isDir() ? QString() : HumanSize(file.size()));
        row->setData(3, Qt::UserRole + 1, file.isDir() ? -1 : file.size());
        row->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        row->setSelected(selected.contains(item.path));
    }
    m_status->setText(m_items.isEmpty() ? tr("0 object(s)") : m_items.size() == 1 ? tr("1 item") : tr("%1 items").arg(m_items.size()));
    UpdateActions();
}

QList<TrashCan::Item> TrashWindow::Selection() const
{
    QList<TrashCan::Item> items;
    for (auto const* row : m_list->selectedItems())
        items << m_items.at(row->data(0, s_indexRole).toInt());
    return items;
}

void TrashWindow::UpdateActions()
{
    bool const selected = !m_list->selectedItems().isEmpty();
    m_restore->setEnabled(selected);
    m_delete->setEnabled(selected);
    m_empty->setEnabled(!m_items.isEmpty());
}

void TrashWindow::Restore()
{
    QStringList errors;
    for (auto const& item : Selection()) {
        if (auto const error = TrashCan::Restore(item); !error.isEmpty())
            errors << error;
    }
    Load();
    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Restore"), errors.mid(0, 10).join(QLatin1Char('\n')));
}

void TrashWindow::DeleteSelected()
{
    auto const items = Selection();
    if (items.isEmpty())
        return;
    auto const question = items.size() == 1
        ? tr("Do you want to delete \"%1\" permanently? This can't be undone.").arg(QFileInfo(items.first().original).fileName())
        : tr("Do you want to delete these %1 items permanently? This can't be undone.").arg(items.size());
    if (QMessageBox::warning(this, tr("Delete Permanently"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        Delete(items, this);
}

void TrashWindow::Empty(QWidget* parent)
{
    auto const items = TrashCan::Items();
    if (items.isEmpty())
        return;
    if (QMessageBox::warning(parent, tr("Confirm Multiple File Delete"), tr("Are you sure you want to delete these %1 items? This can't be undone.").arg(items.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        == QMessageBox::Yes) {
        Delete(items, parent);
        Sound::Play("EmptyRecycleBin");
    }
}

void TrashWindow::Delete(QList<TrashCan::Item> const& items, QWidget* parent)
{
    QProgressDialog progress(tr("Deleting..."), tr("Cancel"), 0, int(items.size()), parent);
    progress.setWindowTitle(tr("Recycle Bin"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    QStringList errors; // only of the thread, until it ends
    std::atomic<int> done { 0 };
    std::atomic<bool> cancelled { false };
    std::unique_ptr<QThread> const thread(QThread::create([&] {
        for (auto const& item : items) {
            if (cancelled)
                break;
            if (auto const error = TrashCan::Delete(item); !error.isEmpty())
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
    if (!errors.isEmpty())
        QMessageBox::warning(parent, tr("Recycle Bin"), errors.mid(0, 10).join(QLatin1Char('\n')));
}

}
