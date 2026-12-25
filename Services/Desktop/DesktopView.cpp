// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include "DesktopMenu.h"

#include <LibVitreShell/ProgramFile.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/IconDelegate.h>
#include <LibVitreShell/TrashCan.h>
#include <LibVitreTheme/Skin.h>
#include <VistaDialogs.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QStandardPaths>

namespace Vitre {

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

    connect(this, &QAbstractItemView::doubleClicked, this, [this](QModelIndex const& index) {
        if (!m_singleClick)
            Open(index);
    });
    connect(this, &QAbstractItemView::clicked, this, [this](QModelIndex const& index) {
        if (m_singleClick && !(QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
            Open(index);
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &DesktopView::LoadSettings);
    LoadSettings();
}

void DesktopView::LoadSettings()
{
    m_wallpaper.Load();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_singleClick = settings.GetBool("FileManager", "SingleClick").value_or(false);
    static_cast<IconDelegate*>(itemDelegate())->SetLabels(m_wallpaper.Color(), m_wallpaper.HasLabelShadows());
    viewport()->update();
}

void DesktopView::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(viewport());
        painter.setClipRegion(event->region());
        // In Windows Vista, it goes on below the taskbar, where WallpaperView has it.
        m_wallpaper.Paint(painter, XdgPaths::IsSince("Vista") ? QRect(viewport()->mapFromGlobal(screen()->geometry().topLeft()), screen()->size()) : viewport()->rect());
    }
    if (!m_iconsHidden)
        IconView::paintEvent(event);
}

void DesktopView::ShowIcons(bool show)
{
    m_iconsHidden = !show;
    viewport()->repaint(); // the session is about to end
}

static void RunFileManager(QString const& argument) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), argument }); }

void DesktopView::Open(QModelIndex const& index)
{
    if (m_model.IsTrash(index))
        RunFileManager(QStringLiteral("trash:/"));
    else if (m_model.IsComputer(index))
        RunFileManager(QStringLiteral("computer:/"));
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
    if (XdgPaths::IsSince("Vista") && ThemeWatcher::Instance().Current().GetSkin() && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ConfirmDelete").value_or(true) && !paths.isEmpty() && !ConfirmDelete(this, paths, false))
        return;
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
        bool const isProgram = m_model.IsRemovable(index) && ProgramTypeOf(m_model.FileAt(index)) != ProgramType::None;
        if (isProgram)
            menu.addAction(tr("&Run"), this, [this, index = QPersistentModelIndex(index)] { Open(index); });
        menu.addAction(tr("&Open"), this, [this, isProgram, index = QPersistentModelIndex(index)] {
            if (isProgram)
                m_launcher.OpenFile(m_model.FileAt(index), false);
            else
                Open(index);
        });
        menu.setDefaultAction(menu.actions().first());
        if (m_model.IsTrash(index)) {
            menu.addSeparator();
            menu.addAction(tr("Empty Recycle &Bin"), this, [] { RunFileManager(QStringLiteral("--empty-trash")); })->setEnabled(TrashCan::Count() > 0);
        }
        if (m_model.IsComputer(index)) {
            menu.addSeparator();
            menu.addAction(tr("P&roperties"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemProperties") }); });
        }
        if (m_model.IsRemovable(index)) {
            menu.addSeparator();
            menu.addAction(tr("Copy as P&ath"), this, [path = m_model.FileAt(index).filePath()] { QApplication::clipboard()->setText(path); });
            menu.addSeparator();
            menu.addAction(tr("&Delete"), this, &DesktopView::MoveSelectionToTrash);
            menu.addAction(tr("Rena&me"), this, [this, index = QPersistentModelIndex(index)] { edit(index); });
            menu.addSeparator();
            menu.addAction(tr("P&roperties"), this, [path = m_model.FileAt(index).filePath()] {
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), path });
            });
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
