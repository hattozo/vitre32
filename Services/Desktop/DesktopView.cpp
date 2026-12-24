// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include "DesktopMenu.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32Shell/TrashCan.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QStandardPaths>

namespace Vitre32 {

DesktopView::DesktopView()
    : IconView(true)
{
    setWindowTitle(QStringLiteral("Desktop"));
    setModel(&m_model);
    setFlow(QListView::TopToBottom);
    setWrapping(true);
    setMovement(QListView::Static);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setDragDropMode(QAbstractItemView::DragDrop); // onto the trash
    setDefaultDropAction(Qt::MoveAction);
    setDropIndicatorShown(false);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);

    connect(this, &QAbstractItemView::doubleClicked, this, &DesktopView::Open);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &DesktopView::LoadWallpaper);
    LoadWallpaper();
}

void DesktopView::LoadWallpaper()
{
    m_wallpaper.Load();
    viewport()->update();
}

void DesktopView::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(viewport());
        painter.setClipRegion(event->region());
        m_wallpaper.Paint(painter, viewport()->rect());
    }
    IconView::paintEvent(event);
}

static void RunFileManager(QString const& argument) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), argument }); }

void DesktopView::Open(QModelIndex const& index)
{
    if (m_model.IsTrash(index))
        RunFileManager(QStringLiteral("trash:/"));
    else
        m_launcher.OpenFile(m_model.FileAt(index));
}

void DesktopView::MoveSelectionToTrash()
{
    QStringList paths;
    for (auto const& index : selectionModel()->selectedIndexes()) {
        if (m_model.IsRemovable(index))
            paths << m_model.FileAt(index).filePath();
    }
    DesktopModel::MoveToTrash(paths);
}

void DesktopView::EditName(QString const& file)
{
    m_model.Reload();
    for (int row = 0; row < m_model.rowCount(); ++row) {
        if (auto const index = m_model.index(row, 0); m_model.IsRemovable(index) && m_model.FileAt(index).fileName() == file) {
            setCurrentIndex(index);
            edit(index);
        }
    }
}

void DesktopView::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    auto const index = indexAt(event->pos());
    if (index.isValid()) {
        menu.addAction(tr("&Open"), this, [this, index = QPersistentModelIndex(index)] { Open(index); });
        if (!m_model.IsTrash(index)) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("Copy as P&ath"), this,
                [path = m_model.FileAt(index).filePath()] { QApplication::clipboard()->setText(path); });
        }
        if (m_model.IsTrash(index)) {
            menu.addSeparator();
            menu.addAction(QIcon::fromTheme(QStringLiteral("user-trash")), tr("&Empty Trash..."), this, [] { RunFileManager(QStringLiteral("--empty-trash")); })
                ->setEnabled(TrashCan::Count() > 0);
        }
        if (m_model.IsRemovable(index)) {
            menu.addSeparator();
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), tr("&Rename"), this, [this, index = QPersistentModelIndex(index)] { edit(index); });
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Move to &Trash"), this, &DesktopView::MoveSelectionToTrash);
        }
    } else {
        FillDesktopMenu(menu, m_launcher, [this](QString const& file) { EditName(file); });
    }
    menu.exec(event->globalPos());
}

void DesktopView::keyPressEvent(QKeyEvent* event)
{
    if (state() != QAbstractItemView::EditingState) {
        if (event->key() == Qt::Key_Delete) {
            MoveSelectionToTrash();
            return;
        }
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid()) {
            Open(currentIndex());
            return;
        }
    }
    IconView::keyPressEvent(event);
}

}
