// SPDX-License-Identifier: BSD-2-Clause
#include "MainWindow.h"

#include "ShellStyle.h"

#include "AddressBar.h"
#include "ArchiveOperation.h"
#include "DiscImage.h"
#include "Drives.h"
#include "BarButton.h"
#include "BandLines.h"
#include "ControlPages.h"
#include "FileOperation.h"
#include "FileTiles.h"
#include "InfoPanel.h"
#include "Favorites.h"
#include "FileTable.h"
#include "FolderTree.h"
#include "PropertiesDialog.h"
#include "SearchCompanion.h"
#include "SearchWindow.h"
#include "TaskPane.h"
#include "TileView.h"
#include "TrashView.h"
#include <LibVitreShell/PermanentMounts.h>
#include <LibVitreShell/UnmountedDrives.h>
#include "SearchResults.h"
#include "UndoHistory.h"
#include "LibraryPages.h"
#include "VistaBars.h"
#include "VistaDialogs.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Restrictions.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/IconView.h>
#include <LibVitreShell/MakeShortcuts.h>
#include <LibVitreShell/ProgramFile.h>
#include <LibVitreShell/RootFiles.h>

#include <LibVitreCore/SysInfo.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreWayland/OnlyOne.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QActionGroup>
#include <QBuffer>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStorageInfo>
#include <QTabBar>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <array>

namespace Vitre {

static QString const ConnectionsPage = QStringLiteral("connections");

// Only Windows XP has these two views: its numbers after those of 2000
static bool HasTiles() { return XdgPaths::Edition() == "XP"; }
static constexpr int s_tiles = 3;

static constexpr auto s_filter = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs | QDir::System;
// What other file managers use to tell cutting from copying.

static void Remember(char const* key, bool value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("FileManager", key, value ? "true" : "false");
    settings.Save(XdgPaths::SettingsFile());
}

namespace {

// The etched box around the tree, with a line below its title. Measured from
// Windows 2000.
class FolderPane final : public QWidget {
public:
    static constexpr int TitleHeight = 21; // with the line

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, FrameStyle::SunkenBox);
        painter.fillRect(2, 1 + TitleHeight, width() - 4, 1, ToQColor(theme[ColorRole::ButtonShadow]));
    }
};

class CloseButton final : public QAbstractButton {
public:
    explicit CloseButton(QSize size)
    {
        setFixedSize(size);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        ButtonState state;
        state.hovered = underMouse();
        state.pressed = isDown();
        if (state.hovered || state.pressed)
            StylePainter::DrawButton(canvas, FromQRect(rect()), theme, ButtonStyle::Tool, state);
        StylePainter::DrawPixelGlyph(canvas, FromQRect(rect().translated(isDown(), isDown())), PixelGlyph::Close, theme[ColorRole::ButtonText]);
    }
};

}

// The side buttons of a mouse, wherever in the window the pointer is.
bool MainWindow::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::KeyPress && m_isVista) {
        auto const* focused = qobject_cast<QWidget*>(object);
        if (focused && focused->window() == this && OpenHiddenMenu(*static_cast<QKeyEvent*>(event)))
            return true;
    }
    // Pressing one twice quickly counts as two.
    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick)
        return QMainWindow::eventFilter(object, event);
    auto const button = static_cast<QMouseEvent*>(event)->button();
    // A click elsewhere puts the menu bar of Windows Vista away again.
    if (auto const* clicked = qobject_cast<QWidget*>(object); m_isVista && clicked && clicked->window() == this && clicked != m_menuBar && m_menuBar && !m_menuBar->isHidden() && !m_showMenu->isChecked())
        SetMenuShown(false);
    // Only opens a menu, and not the folder
    if (button == Qt::RightButton && object == m_tree->viewport())
        return true;
    if (button == Qt::MiddleButton && MiddleClicked(object, static_cast<QMouseEvent*>(event)->position().toPoint()))
        return true;
    auto const* widget = qobject_cast<QWidget*>(object);
    if ((button != Qt::BackButton && button != Qt::ForwardButton) || !widget || widget->window() != this)
        return QMainWindow::eventFilter(object, event);
    (button == Qt::BackButton ? m_back : m_forward)->trigger(); // nothing if there is nowhere to go
    return true;
}

// What it remembers of folders and windows
static std::filesystem::path FoldersFile() { return XdgPaths::SettingsFile().parent_path() / "Folders.ini"; }
// Each version has windows of another size.
static std::string SizeSection() { return "Window " + XdgPaths::Edition(); }

MainWindow::MainWindow(QString const& path, bool withFolders)
    : m_isVista(HasVistaExplorer())
    , m_startWithFolders(withFolders || m_isVista)
    , m_model(new FileModel(this))
    , m_selection(new QItemSelectionModel(m_model, this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    if (m_isVista) {
        setAttribute(Qt::WA_TranslucentBackground); // for the glass
        WhenItHasASurface(*this, [this] { SetGlass(*this, GlassKind::Window, IsClassicExplorer() ? QRect() : QRect(0, 0, 1, NavigationBar::Height)); });
    }
    m_model->setFilter(s_filter);
    m_model->OfferProtected();
    // Not while the editor of the name is still closing
    connect(m_model, &FileModel::RenameWanted, this, &MainWindow::RenameTo, Qt::QueuedConnection);
    CreateTabs();
    CreateViews();
    CreateActions();
    if (m_isVista)
        CreateVistaBars();
    else
        CreateToolBars();
    qApp->installEventFilter(this);
    resize(m_isVista ? QSize(784, 533) : QSize(644, 511));
    // As large as the last one that was closed
    if (auto const folders = ConfigFile::Load(FoldersFile())) {
        auto const section = SizeSection();
        QSize const last(folders->GetInt(section, "Width").value_or(0), folders->GetInt(section, "Height").value_or(0));
        auto const whole = screen()->availableSize();
        // One that fills the screen without being maximized is from an older version,
        // which mistook the one for the other.
        if (last.width() >= 200 && last.height() >= 150 && (last.width() < whole.width() - 24 || last.height() < whole.height() - 100))
            resize(last.boundedTo(whole));
        m_plainSize = size();
        if (folders->GetBool(section, "Maximized").value_or(false))
            setWindowState(windowState() | Qt::WindowMaximized);
    }

    auto const drop = [](QStringList const& files, QString const& directory, bool move) {
        FileOperation::Start(move ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, directory);
    };
    connect(m_model, &FileModel::Dropped, this, drop);
    connect(m_folders, &FolderTree::Dropped, this, drop);
    // Several changes in a row need only one update.
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(0);
    connect(timer, &QTimer::timeout, this, [this] {
        // The directory may have been deleted.
        if (!IsVirtual() && !QFileInfo(m_path).isDir()) {
            Navigate(IsLibrary() ? LibrariesPlace : ParentOf(m_path));
            return;
        }
        if (!m_toSelect.isEmpty())
            SelectWhenListed(m_toSelect);
        if (m_isVista) {
            m_hasPictures = false;
            for (auto const& folder : IsLibrary() ? m_library->Existing() : QStringList { m_path }) {
                auto const root = m_model->index(folder);
                for (int row = 0; row < std::min(m_model->rowCount(root), 2000) && !m_hasPictures; ++row)
                    m_hasPictures = Thumbnails::IsPicture(m_model->fileInfo(m_model->index(row, 0, root)));
            }
        }
        UpdateActions();
        UpdateStatus();
        // Qt only knows of its own columns when it reports changes.
        m_table->viewport()->update();
        if (m_fitColumns && m_model->rowCount(m_table->rootIndex()) > 0) {
            m_fitColumns = false;
            m_table->FitColumns();
        }
    });
    auto const later = qOverload<>(&QTimer::start);
    connect(m_model, &QFileSystemModel::directoryLoaded, timer, later);
    connect(m_model, &QAbstractItemModel::rowsInserted, timer, later);
    connect(m_model, &QAbstractItemModel::rowsRemoved, timer, later);
    connect(m_model, &QAbstractItemModel::dataChanged, timer, later);
    connect(m_model, &QAbstractItemModel::layoutChanged, timer, later);
    connect(m_selection, &QItemSelectionModel::selectionChanged, timer, later);
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::UpdateActions);
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::ShowCut);
    ShowCut();

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    ApplyOptions();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &MainWindow::ApplyOptions);
    connect(m_table->header(), &QHeaderView::sortIndicatorChanged, this, &MainWindow::SaveView);
    Navigate(path);
    m_isLoadingView = false;
}

// Tabs

void MainWindow::CreateTabs()
{
    m_tabBar = new QTabBar;
    m_tabBar->setObjectName(QStringLiteral("tabs"));
    m_tabBar->setMovable(true);
    m_tabBar->setExpanding(false);
    m_tabBar->setProperty("vitreRoomy", m_isVista); // see VitreStyle
    m_tabBar->setElideMode(Qt::ElideRight);
    m_tabBar->setUsesScrollButtons(true);
    m_tabBar->setFocusPolicy(Qt::NoFocus);
    // To take files to another tab
    m_tabBar->setAcceptDrops(true);
    m_tabBar->setChangeCurrentOnDrag(true);
    m_tabBar->addTab(QString());
    m_tabBar->setTabData(0, m_tab);
    m_tabs.insert(m_tab, {});
    m_tabBar->hide();
    connect(m_tabBar, &QTabBar::currentChanged, this, &MainWindow::ShowTab);
    connect(m_tabBar, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index < 0)
            OpenTab(Here());
    });
    m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabBar, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        int const index = m_tabBar->tabAt(position);
        menu->addAction(tr("&New Tab"), this, [this] { OpenTab(Here()); });
        if (index >= 0) {
            auto const key = m_tabBar->tabData(index);
            auto const now = [this, key] {
                for (int i = 0; i < m_tabBar->count(); ++i) {
                    if (m_tabBar->tabData(i) == key)
                        return i;
                }
                return -1;
            };
            menu->addSeparator();
            menu->addAction(tr("&Close"), this, [this, now] { CloseTab(now()); });
            menu->addAction(tr("Close &Other Tabs"), this, [this, now] {
                if (now() < 0)
                    return;
                m_tabBar->setCurrentIndex(now());
                for (int i = m_tabBar->count() - 1; i >= 0; --i) {
                    if (i != now())
                        CloseTab(i);
                }
            });
        }
        menu->popup(m_tabBar->mapToGlobal(position));
    });
}

void MainWindow::NameTab(int index, QString const& path)
{
    m_tabBar->setTabText(index, NameOfPlace(path).replace(QLatin1Char('&'), QLatin1String("&&")));
    m_tabBar->setTabIcon(index, IconOfPlace(path));
    m_tabBar->setTabToolTip(index, path.contains(QLatin1String(":/")) ? QString() : path);
}

void MainWindow::OpenTab(QString const& path, bool inBackground)
{
    int const key = ++m_lastTab;
    m_tabs.insert(key, { .path = path, .history = { path }, .position = 0, .selection = {}, .scroll = 0 });
    int index = 0;
    {
        QSignalBlocker const blocker(m_tabBar);
        index = m_tabBar->insertTab(m_tabBar->currentIndex() + 1, QString());
        m_tabBar->setTabData(index, key);
    }
    NameTab(index, path);
    for (int i = 0; i < m_tabBar->count(); ++i) {
        if (m_tabBar->tabButton(i, QTabBar::RightSide))
            continue;
        auto* button = new CloseButton(m_isVista ? QSize(14, 13) : QSize(16, 15));
        button->setToolTip(tr("Close"));
        connect(button, &QAbstractButton::clicked, this, [this, button] {
            for (int tab = 0; tab < m_tabBar->count(); ++tab) {
                if (m_tabBar->tabButton(tab, QTabBar::RightSide) == button) {
                    CloseTab(tab);
                    return;
                }
            }
        });
        m_tabBar->setTabButton(i, QTabBar::RightSide, button);
    }
    m_tabBar->show();
    if (!inBackground)
        m_tabBar->setCurrentIndex(index);
}

void MainWindow::ShowTab(int index)
{
    int const key = m_tabBar->tabData(index).toInt();
    if (index < 0 || key == m_tab || !m_tabs.contains(key))
        return;
    if (auto const old = m_tabs.find(m_tab); old != m_tabs.end())
        *old = { .path = Here(), .history = m_history, .position = m_position, .selection = Selection(), .scroll = CurrentView()->verticalScrollBar()->value() };
    m_tab = key;
    auto const tab = m_tabs.value(key);
    m_library.reset();
    m_path = tab.path; // no sound, as it isn't a new place
    m_history = tab.history;
    m_position = tab.position;
    Navigate(tab.path, false);
    if (Here() != tab.path)
        return;
    if (!IsVirtual()) {
        for (auto const& path : tab.selection) {
            if (auto const row = m_model->index(path); row.isValid() && row.parent() == m_icons->rootIndex())
                m_selection->select(row, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    }
    CurrentView()->setFocus();
    QTimer::singleShot(0, this, [this, key, scroll = tab.scroll] {
        if (key == m_tab)
            CurrentView()->verticalScrollBar()->setValue(scroll);
    });
}

void MainWindow::CloseTab(int index)
{
    if (index < 0)
        return;
    if (m_tabBar->count() == 1) {
        close();
        return;
    }
    m_tabs.remove(m_tabBar->tabData(index).toInt());
    auto* button = m_tabBar->tabButton(index, QTabBar::RightSide);
    m_tabBar->removeTab(index); // shows the next one
    if (button)
        button->deleteLater(); // it may be what was clicked
    m_tabBar->setVisible(m_tabBar->count() > 1);
}

void MainWindow::StepTab(int step)
{
    int const count = m_tabBar->count();
    m_tabBar->setCurrentIndex((m_tabBar->currentIndex() + step + count) % count);
}

QAbstractItemView* MainWindow::ViewOf(QObject const* viewport) const
{
    for (auto* view : { static_cast<QAbstractItemView*>(m_tree), static_cast<QAbstractItemView*>(m_icons), static_cast<QAbstractItemView*>(m_table), static_cast<QAbstractItemView*>(m_list), static_cast<QAbstractItemView*>(m_tiles), static_cast<QAbstractItemView*>(m_computer) }) {
        if (!view)
            continue;
        if (view->viewport() == viewport)
            return view;
    }
    return nullptr;
}

// Opens a folder in a tab, or closes a tab.
bool MainWindow::MiddleClicked(QObject* object, QPoint position)
{
    if (object == m_tabBar) {
        CloseTab(m_tabBar->tabAt(position));
        return true;
    }
    auto* view = ViewOf(object);
    if (!view)
        return false;
    auto const index = view->indexAt(position);
    if (!index.isValid())
        return true;
    auto const path = view == m_tree ? m_folders->PathOf(index)
        : view == m_computer         ? index.data(Qt::UserRole).toString()
        : m_model->isDir(index)      ? m_model->filePath(index.siblingAtColumn(0))
                                     : QString();
    if (!path.isEmpty() && !UnmountedDrives::IsPlace(path))
        OpenTab(path, true);
    return true;
}

void MainWindow::CreateViews()
{
    m_folders = new FolderTree(this);
    m_tree = m_isVista ? new VistaTree : new QTreeView;
    m_tree->setModel(m_folders);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(false); // the desktop is always open
    m_tree->setItemsExpandable(true);
    m_tree->setIndentation(m_isVista ? 0 : 19);
    m_tree->setIconSize({ 16, 16 });
    m_tree->setUniformRowHeights(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setExpandsOnDoubleClick(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(false);
    m_tree->setDragDropMode(QAbstractItemView::DropOnly);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setStretchLastSection(false);
    m_tree->expand(m_folders->index(0, 0));
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](QModelIndex const& index) {
        auto const path = m_folders->PathOf(index);
        if (index.isValid() && path != m_path) {
            Navigate(path);
        }
    });
    connect(m_folders, &FolderTree::RenameWanted, this, &MainWindow::RenameTo, Qt::QueuedConnection);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &MainWindow::ShowTreeMenu);
    if (m_isVista) {
        CreateVistaPane();
    } else {
    m_pane = new FolderPane;
    auto* column = new QVBoxLayout(m_pane);
    column->setContentsMargins(2, 2, 2, 2);
    column->setSpacing(0);
    auto* title = new QHBoxLayout;
    title->setContentsMargins(5, 0, 3, 1);
    auto* name = new QLabel(tr("Folders"));
    name->setFixedHeight(FolderPane::TitleHeight - 1);
    title->addWidget(name, 1);
    auto* close = new CloseButton({ 16, 15 });
    close->setToolTip(tr("Close"));
    connect(close, &QAbstractButton::clicked, this, [this] { m_showFolders->trigger(); });
    title->addWidget(close);
    column->addLayout(title);
    m_tree->setFrameStyle(QFrame::NoFrame);
    column->addWidget(m_tree, 1);
    }

    if (m_isVista)
        m_icons = m_vistaIcons = new VistaIcons;
    else
        m_icons = new IconView(false);
    m_icons->setObjectName(QStringLiteral("files"));
    m_icons->setMovement(QListView::Snap);
    m_icons->setUniformItemSizes(true);
    SetUpView(*m_icons);

    m_table = new FileTable;
    SetUpView(*m_table);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(0, Qt::AscendingOrder);
    if (m_isVista)
        m_table->FitColumns(); // their order, before the first files come

    m_list = new QListView;
    m_list->setWrapping(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setIconSize({ 16, 16 });
    SetUpView(*m_list);
    if (HasTiles()) {
        m_tiles = new FileTiles;
        m_tiles->setObjectName(QStringLiteral("tiles"));
        SetUpView(*m_tiles);
    }

    // A drive can be dragged to the favorites, but never as files: all of it would be copied.
    class DrivesModel final : public QStandardItemModel {
    public:
        using QStandardItemModel::QStandardItemModel;
        QMimeData* mimeData(QModelIndexList const& indexes) const override
        {
            QStringList places;
            for (auto const& index : indexes)
                places << index.data(Qt::UserRole).toString();
            return Favorites::MakeDrag(places);
        }
        Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }
    };
    m_computerModel = new DrivesModel(this);
    // Windows XP has groups of tiles.
    m_computer = m_isVista ? static_cast<QListView*>(new TileView(TileView::Look::Drives)) : TaskPane::IsAvailable() ? new TileView(TileView::Look::Groups) : static_cast<QListView*>(new IconView(false));
    m_computer->setObjectName(QStringLiteral("computer"));
    m_computer->setModel(m_computerModel);
    m_computer->setMovement(QListView::Static);
    m_computer->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_computer->setDragEnabled(m_isVista);
    connect(m_computer, &QAbstractItemView::activated, this, [this](QModelIndex const& index) {
        auto const path = index.data(Qt::UserRole).toString();
        UnmountedDrives::IsPlace(path) ? MountDrive(path) : OpenFolder(path);
    });
    m_unmounted = new UnmountedDrives(this);
    connect(m_unmounted, &UnmountedDrives::Changed, this, [this] {
        // Not under the hands of the user, if it is all the same
        if (m_path == ComputerPlace && !m_isSearching && DrivesNow() != m_drivesShown)
            ShowComputer();
        else if (m_isVista && m_links && DrivesNow() != m_drivesShown)
            UpdateLinks();
    });
    connect(m_computer->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::UpdateStatus);

    m_computer->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_computer, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        auto const index = m_computer->indexAt(position);
        if (!index.isValid()) {
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction(m_refresh);
            menu->addSeparator();
            menu->addAction(m_properties);
            menu->popup(m_computer->viewport()->mapToGlobal(position));
            return;
        }
        auto const path = index.data(Qt::UserRole).toString();
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (UnmountedDrives::IsPlace(path)) {
            auto const* shown = m_unmounted->Find(path);
            menu->setDefaultAction(menu->addAction(shown && shown->isAudio ? tr("&Play") : tr("&Open"), this, [this, path] { MountDrive(path); }));
            if (auto const* drive = m_unmounted->Find(path); drive && drive->isOptical) {
                menu->addSeparator();
                menu->addAction(tr("E&ject"), this, [device = drive->device] { UnmountedDrives::OpenTray(device); });
            } else {
                menu->addAction(tr("&Mount"), this, [this, path] { MountDrive(path, false); });
                if (drive && PermanentMounts::IsAvailable())
                    menu->addAction(XdgPaths::IsSince("7") ? tr("Mount at &startup...") : tr("Mount at &Startup..."), this, [this, device = drive->device, name = drive->name] { PermanentMounts::Ask(this, device, QString(name).remove(QStringLiteral(" (%1)").arg(device)), [this] {
                        if (m_path == ComputerPlace)
                            ShowComputer();
                    }); });
            }
            menu->popup(m_computer->viewport()->mapToGlobal(position));
            return;
        }
        bool const isSeven = XdgPaths::IsSince("7");
        menu->setDefaultAction(menu->addAction(tr("&Open"), this, [this, path] { OpenFolder(path); }));
        if (!isSeven)
            menu->addAction(tr("E&xplore"), this, [path] { (new MainWindow(path, true))->show(); });
        menu->addAction(isSeven ? tr("Open in new &tab") : tr("Open in New &Tab"), this, [this, path] { OpenTab(path); });
        if (isSeven)
            menu->addAction(tr("Op&en in new window"), this, [path] { (new MainWindow(path))->show(); });
        if (!m_isVista)
            menu->addAction(tr("S&earch..."), this, [path] { (new SearchWindow(path))->show(); });
        if (DiscImage::CanUnmount(path)) {
            menu->addSeparator();
            menu->addAction(tr("E&ject"), this, [this, path] {
                if (DiscImage::Unmount(path, this) && m_path == ComputerPlace)
                    ShowComputer();
            });
        }
        Drives::AddToMenu(*menu, path, index.data().toString(), this, [this] {
            if (m_path == ComputerPlace)
                ShowComputer();
        });
        menu->popup(m_computer->viewport()->mapToGlobal(position));
    });

    m_controlModel = new QStandardItemModel(this);
    if (m_isVista) {
        auto* icons = new VistaIcons;
        icons->SetSize(VistaIcons::Size::Medium);
        m_control = icons;
    } else {
        m_control = new IconView(false);
    }
    m_control->setModel(m_controlModel);
    m_control->setMovement(QListView::Static);
    m_control->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_control, &QAbstractItemView::activated, this, [this](QModelIndex const& index) {
        if (auto const* entry = m_launcher.Find(index.data(Qt::UserRole).toString()))
            m_launcher.Launch(*entry);
    });
    connect(m_control->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::UpdateStatus);
    connect(&m_launcher, &Launcher::Changed, this, [this] {
        if (m_path == ControlPlace)
            ShowControlPanel();
    });

    m_categoryModel = new QStandardItemModel(this);
    m_categories = new TileView(TileView::Look::Categories);
    m_categories->setModel(m_categoryModel);
    m_categories->SetTitle(tr("Pick a category"));
    connect(m_categories, &QAbstractItemView::activated, this, [this](QModelIndex const& index) {
        OpenCategory(index.data(Qt::UserRole).toString());
    });
    m_trashView = new TrashView;
    connect(m_trashView, &TrashView::Changed, this, [this] {
        if (m_path != TrashPlace)
            return;
        UpdateActions();
        UpdateStatus();
    });
    connect(m_trashView, &QTreeWidget::itemActivated, this, [this] { ShowProperties(); });
    connect(m_trashView, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (m_trashView->itemAt(position)) {
            menu->addAction(m_restore);
            menu->addSeparator();
            menu->addAction(m_trash);
            menu->addSeparator();
            menu->addAction(m_properties);
        } else {
            m_trashView->clearSelection();
            menu->addAction(m_emptyTrash);
        }
        menu->popup(m_trashView->viewport()->mapToGlobal(position));
    });

    m_views = new QStackedWidget;
    for (auto* view : { static_cast<QWidget*>(m_icons), static_cast<QWidget*>(m_table), static_cast<QWidget*>(m_list), static_cast<QWidget*>(m_computer), static_cast<QWidget*>(m_control), static_cast<QWidget*>(m_categories), static_cast<QWidget*>(m_trashView) })
        m_views->addWidget(view);
    if (m_tiles)
        m_views->addWidget(m_tiles);
    if (TaskPane::IsAvailable())
    {
        m_views->addWidget(m_categoryPage = new CategoryPage);
        m_connectionModel = new QStandardItemModel(this);
        m_connections = new TileView(TileView::Look::Groups);
        m_connections->setObjectName(QStringLiteral("connections"));
        m_connections->setFrameStyle(QFrame::NoFrame);
        m_connections->setModel(m_connectionModel);
        m_connections->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_views->addWidget(m_connections);
        m_connectionWatcher = new ConnectionWatcher(this);
        connect(m_connectionWatcher, &ConnectionWatcher::Changed, this, [this] {
            if (m_category == ConnectionsPage)
                ShowConnections();
        });
        connect(m_connections->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::UpdateStatus);
        connect(m_connections, &QAbstractItemView::activated, this, [](QModelIndex const& index) {
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("network"), index.data(Qt::UserRole).toString() });
        });
        m_connections->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_connections, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
            auto const* chosen = m_connections->indexAt(position).isValid() ? ChosenConnection() : nullptr;
            if (!chosen)
                return;
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            auto const connection = *chosen;
            auto const again = [this] { m_connectionWatcher->Refresh(); };
            if (Connection::HasManager())
                menu->addAction(connection.isDisabled ? tr("En&able") : tr("Disa&ble"), this, [this, connection, again] { connection.SetEnabled(connection.isDisabled, this, again); });
            auto* status = menu->addAction(tr("Stat&us"), this, [this] { Q_EMIT m_connections->activated(m_connections->currentIndex()); });
            status->setEnabled(!connection.isDisabled);
            if (Connection::HasManager())
                menu->addAction(tr("Re&pair"), this, [this, connection, again] { connection.Repair(this, again); })->setEnabled(!connection.isDisabled);
            if (!connection.isDisabled)
                menu->setDefaultAction(status);
            menu->addSeparator();
            menu->addAction(tr("P&roperties"), this, [this] { Connection::OpenSettings(this); });
            menu->popup(m_connections->viewport()->mapToGlobal(position));
        });
    }
    if (m_isVista) {
        LayOutLikeVista();
        return;
    }

    auto* splitter = new QSplitter;
    splitter->setObjectName(QStringLiteral("panes"));
    splitter->addWidget(m_pane);
    auto* page = new QFrame;
    if (TaskPane::IsAvailable())
        page->setFrameStyle(QFrame::NoFrame);
    else
        page->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    auto* pageRow = new QHBoxLayout(page);
    pageRow->setContentsMargins(0, 0, 0, 0);
    pageRow->setSpacing(0);
    m_info = new InfoPanel;
    pageRow->addWidget(m_info);
    m_tasks = new TaskPane;
    pageRow->addWidget(m_tasks);
    pageRow->addWidget(m_views, 1);
    for (auto* view : m_views->findChildren<QAbstractItemView*>())
        view->setFrameStyle(QFrame::NoFrame);
    splitter->addWidget(page);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 200, 444 });
    splitter->setChildrenCollapsible(false);
    // Below the address, as everything above follows the tab.
    auto* central = new QWidget;
    auto* below = new QVBoxLayout(central);
    below->setContentsMargins(0, 0, 0, 0);
    below->setSpacing(0);
    below->addWidget(m_tabBar);
    below->addWidget(splitter, 1);
    setCentralWidget(central);

    m_status = new QLabel;
    m_sizes = new QLabel;
    m_sizes->setFixedWidth(74);
    m_zone = new QLabel;
    m_zone->setFixedWidth(148);
    statusBar()->addWidget(m_status, 1);
    statusBar()->addWidget(m_sizes);
    statusBar()->addWidget(m_zone);
    m_zone->setText(QStringLiteral("<img src='data:image/png;base64,%1'> %2").arg([] {
        QByteArray png;
        QBuffer buffer(&png);
        QIcon::fromTheme(QStringLiteral("my-computer")).pixmap(16, 16).save(&buffer, "PNG");
        return QString::fromLatin1(png.toBase64());
    }(), tr("My Computer")));
}

void MainWindow::SetUpView(QAbstractItemView& view)
{
    view.setModel(m_model);
    auto* unused = view.selectionModel();
    view.setSelectionModel(m_selection);
    delete unused;
    view.setSelectionMode(QAbstractItemView::ExtendedSelection);
    view.setEditTriggers(QAbstractItemView::NoEditTriggers);
    view.setDragEnabled(true);
    view.setAcceptDrops(true);
    view.setDropIndicatorShown(false);
    view.setDragDropMode(QAbstractItemView::DragDrop);
    view.setDefaultDropAction(Qt::MoveAction);
    view.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&view, &QAbstractItemView::activated, this, qOverload<QModelIndex const&>(&MainWindow::Open));
    connect(&view, &QWidget::customContextMenuRequested, this, [this, &view](QPoint position) { ShowContextMenu(view, position); });
}

void MainWindow::CreateActions()
{
    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, auto&& callback) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        // As in Windows: pictures are for the toolbars, and keys for the menu bar.
        action->setIconVisibleInMenu(false);
        action->setShortcutVisibleInContextMenu(false);
        connect(action, &QAction::triggered, this, callback);
        addAction(action);
        return action;
    };
    m_back = make(tr("&Back"), "go-previous", QKeySequence(Qt::ALT | Qt::Key_Left), [this] { GoInHistory(-1); });
    m_forward = make(tr("&Forward"), "go-next", QKeySequence(Qt::ALT | Qt::Key_Right), [this] { GoInHistory(1); });
    m_up = make(tr("&Up"), "go-up", QKeySequence(Qt::ALT | Qt::Key_Up), [this] {
        if (m_isVista && !m_category.isEmpty()) {
            auto const parent = ControlPages::ParentOf(m_category);
            Navigate(ControlPlace + (XdgPaths::IsSince("7") ? parent : QString()));
            return;
        }
        if (m_categoryPage && !m_category.isEmpty()) {
            Navigate(m_category == ConnectionsPage ? ControlPlace + QStringLiteral("network") : ControlPlace);
            return;
        }
        if (IsLibrary()) {
            Navigate(LibrariesPlace);
            return;
        }
        auto const from = m_path;
        auto const parent = ParentOf(m_path);
        Navigate(m_library && m_library->folders.contains(parent) ? ControlPlace + m_library->Page() : parent);
        SelectWhenListed(from);
    });
    m_home = make(tr("&Home Directory"), "go-home", QKeySequence(Qt::ALT | Qt::Key_Home), [this] { Navigate(QDir::homePath()); });
    m_terminal = make(tr("Open Command &Prompt Here"), "utilities-terminal", QKeySequence(Qt::Key_F4), [this] { m_launcher.OpenTerminal(m_path); });
    m_newFolder = make(tr("&Folder"), "folder", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { Create(tr("New Folder"), true); });
    m_newFile = make(tr("&Text Document"), "text-x-generic", QKeySequence(Qt::CTRL | Qt::Key_N), [this] { Create(tr("New Text Document.txt"), false); });
    m_newFolder->setIconVisibleInMenu(true);
    m_newFile->setIconVisibleInMenu(true);
    m_copyTo = make(tr("Copy To &Folder..."), "", {}, [this] { CopyOrMoveTo(false); });
    m_moveTo = make(tr("Mo&ve To Folder..."), "", {}, [this] { CopyOrMoveTo(true); });
    m_searchHere = make(tr("S&earch..."), "system-search-files", QKeySequence(Qt::Key_F3), [this] { if (m_isVista)
            m_navigation->Search().setFocus();
        else if (m_searchBar && m_searchBar->isVisible())
            m_searchText->setFocus();
        else if (m_showCompanion)
            m_showCompanion->trigger();
        else
            (new SearchWindow(IsVirtual() ? QDir::homePath() : m_path))->show();
    });
    m_open = make(tr("&Open"), "document-open", QKeySequence(Qt::CTRL | Qt::Key_O), [this] {
        for (auto const& path : Selection()) {
            if (QFileInfo const info(path); ProgramTypeOf(info) != ProgramType::None)
                m_launcher.OpenFile(info, false);
            else
                Open(info);
        }
    });
    m_openInTab = make(tr("Open in New &Tab"), "", {}, [this] {
        for (auto const& path : Selection()) {
            if (QFileInfo(path).isDir())
                OpenTab(path);
        }
    });
    auto const step = [this](QList<QKeySequence> const& keys, int by) {
        auto* action = new QAction(this);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, [this, by] { StepTab(by); });
        addAction(action);
    };
    step({ QKeySequence(Qt::CTRL | Qt::Key_Tab), QKeySequence(Qt::CTRL | Qt::Key_PageDown) }, 1);
    step({ QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), QKeySequence(Qt::CTRL | Qt::Key_PageUp) }, -1);
    m_run = make(tr("&Run"), "system-run", {}, [this] {
        for (auto const& path : Selection())
            Open(QFileInfo(path));
    });
    m_restore = make(tr("R&estore"), "", {}, [this] { m_trashView->Restore(m_trashView->Selection()); });
    m_restore->setStatusTip(tr("Returns the selected items to their original locations."));
    m_emptyTrash = make(tr("Empty Recycle &Bin"), "", {}, [this] { TrashView::Empty(this); });
    m_emptyTrash->setStatusTip(tr("Empties the Recycle Bin."));
    m_rename = make(tr("Rena&me"), "", QKeySequence(Qt::Key_F2), [this] { Rename(); });
    m_trash = make(tr("&Delete"), "edit-delete", QKeySequence(Qt::Key_Delete), [this] { Trash(); });
    m_delete = make(tr("Delete Per&manently..."), "", QKeySequence(Qt::SHIFT | Qt::Key_Delete), [this] { DeleteForever(); });
    m_undo = make({}, "edit-undo", QKeySequence(Qt::CTRL | Qt::Key_Z), [this] { UndoOrRedo(true); });
    m_undo->setStatusTip(tr("Undoes the previous file operation."));
    m_redo = make({}, "edit-redo", QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { UndoOrRedo(false); });
    m_redo->setStatusTip(tr("Repeats the file operation that was undone."));
    auto const updateUndo = [this] {
        auto const& history = UndoHistory::Instance();
        m_undo->setText(history.CanUndo() ? tr("&Undo %1").arg(history.UndoName()) : tr("&Undo"));
        m_undo->setEnabled(history.CanUndo());
        m_redo->setText(history.CanRedo() ? tr("&Redo %1").arg(history.RedoName()) : tr("&Redo"));
        m_redo->setEnabled(history.CanRedo());
    };
    connect(&UndoHistory::Instance(), &UndoHistory::Changed, this, updateUndo);
    updateUndo();
    connect(m_model, &QFileSystemModel::fileRenamed, this, [this](QString const& directory, QString const& before, QString const& after) {
        QDir const dir(directory);
        UndoHistory::Instance().Record(tr("Rename"), { { UndoHistory::Change::Kind::Moved, dir.filePath(before), dir.filePath(after) } });
    });
    m_cut = make(tr("Cu&t"), "edit-cut", QKeySequence::Cut, [this] { CopyToClipboard(true); });
    m_copy = make(tr("&Copy"), "edit-copy", QKeySequence::Copy, [this] { CopyToClipboard(false); });
    m_copyPath = make(tr("Copy as P&ath"), "", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), [this] {
        // Of the directory itself if nothing is selected.
        auto const paths = Selection();
        QApplication::clipboard()->setText(paths.isEmpty() ? m_path : paths.join(QLatin1Char('\n')));
    });
    m_paste = make(tr("&Paste"), "edit-paste", QKeySequence::Paste, [this] { Paste(); });
    m_selectAll = make(tr("Select &All"), "", QKeySequence::SelectAll, [this] { CurrentView()->selectAll(); });
    m_properties = make(tr("P&roperties"), "document-properties", QKeySequence(Qt::ALT | Qt::Key_Return), [this] { ShowProperties(); });
    m_showHidden = make(tr("Show &Hidden Files"), "", QKeySequence(Qt::CTRL | Qt::Key_H), [this](bool show) {
        auto const hidden = show ? QDir::Filters(QDir::Hidden) : QDir::Filters();
        m_model->setFilter(s_filter | hidden);
        m_folders->SetShowHidden(show);
        Remember("ShowDotfiles", show);
    });
    m_showHidden->setCheckable(true);

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    // What is shown around the files
    auto const addToLayout = [&](QString const& text, char const* key, QKeySequence const& shortcut, std::function<void(bool)> apply, bool byDefault = true) {
        auto* action = make(text, "", shortcut, [key, apply](bool show) {
            apply(show);
            Remember(key, show);
        });
        bool const shown = settings.GetBool("FileManager", key).value_or(byDefault);
        action->setCheckable(true);
        action->setChecked(shown);
        // Once everything exists
        QTimer::singleShot(0, this, [apply, shown] { apply(shown); });
        return action;
    };
    auto* bars = new QMenu(tr("&Toolbars"), this);
    bars->addAction(addToLayout(tr("&Standard Buttons"), "ShowToolbar", {}, [this](bool show) {
        if (m_tools)
            m_tools->setVisible(show);
    }));
    bars->addAction(addToLayout(tr("&Address Bar"), "ShowLocationBar", {}, [this](bool show) {
        if (!m_location)
            return;
        m_addressAction->setVisible(show);
        m_location->setVisible(show || (m_searchBar && m_searchBar->isVisible()));
    }));
    if (!m_isVista) {
        bars->addAction(addToLayout(tr("Sea&rch Bar"), "ShowSearchBar", {}, [this](bool show) {
            if (show)
                MakeSearchBar();
            if (!m_searchBar)
                return;
            m_searchBar->setVisible(show);
            m_location->setVisible(show || m_addressAction->isVisible());
            if (!show && m_isSearching)
                m_searchText->clear();
        }, false));
    }
    auto* status = addToLayout(tr("Status &Bar"), "ShowStatusBar", {}, [this](bool show) { statusBar()->setVisible(show); }, !m_isVista && !TaskPane::IsAvailable());
    m_showFolders = addToLayout(tr("&Folders"), "ShowFolderPane", QKeySequence(Qt::CTRL | Qt::Key_P), [this](bool show) {
        m_showsPane = show;
        if (m_isVista)
            FitVista();
        else
            m_pane->setVisible(show);
        // Only one of them has room.
        if (show && m_companion && m_companion->isVisible())
            ShowCompanion(false);
        FitInfo();
    }, m_startWithFolders);
    m_showFolders->setIcon(Launcher::ToolbarIcon("folders", "folder"));
    auto* panes = new QMenu(tr("&Explorer Bar"), this);
    panes->addAction(m_showFolders);
    if (HasTiles()) {
        m_showCompanion = make(tr("&Search"), "search", QKeySequence(Qt::CTRL | Qt::Key_E), [this](bool show) { ShowCompanion(show); });
        m_showCompanion->setCheckable(true);
        panes->insertAction(m_showFolders, m_showCompanion);
    }

    if (m_isVista) {
        m_showNavigation = m_showFolders;
        m_showNavigation->setText(tr("&Navigation Pane"));
        m_showMenu = addToLayout(tr("&Menu Bar"), "ShowMenuBar", {}, [this](bool show) { SetMenuShown(show); }, false);
        m_showDetails = addToLayout(tr("&Details Pane"), "ShowDetailsPane", {}, [this](bool) { FitVista(); });
        m_showPreview = addToLayout(tr("&Preview Pane"), "ShowPreviewPane", QKeySequence(Qt::ALT | Qt::Key_P), [this](bool) {
            FitVista();
            UpdateDetails();
        }, false);
    }

    m_viewActions = new QActionGroup(this);
    int number = 0;
    QStringList names { HasTiles() ? tr("Ico&ns") : tr("Lar&ge Icons"), tr("&Details"), tr("&List") };
    if (HasTiles())
        names << tr("Tile&s") << tr("T&humbnails") << tr("&Filmstrip");
    if (m_isVista) {
        names.clear();
        for (int i = 0; i < ViewsPopup::Count; ++i)
            names << ViewsPopup::NameOf(ViewsPopup::View(i));
    }
    for (auto const& text : names) {
        auto* action = make(text, "", QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + number)), [this, number] { SetView(number); });
        action->setCheckable(true);
        action->setChecked(number == 0);
        m_viewActions->addAction(action);
        ++number;
    }
    auto* refresh = m_refresh = make(tr("&Refresh"), "", QKeySequence(Qt::Key_F5), [this] {
        // Reads the directory again.
        auto const path = Here(); // a library is more than its folder
        m_model->setRootPath(QString());
        Navigate(path, false);
    });

    auto* file = menuBar()->addMenu(tr("&File"));
    auto* added = file->addMenu(tr("Ne&w"));
    added->addActions({ m_newFolder });
    added->addSeparator();
    added->addAction(m_newFile);
    m_fileOnly = { added->menuAction(), file->addSeparator(), m_open, m_terminal };
    file->addActions({ m_run, m_open, m_terminal, m_restore });
    file->addSeparator();
    file->addAction(m_emptyTrash);
    m_trashOnly = { m_restore, m_emptyTrash, file->addSeparator() };
    file->addActions({ m_trash, m_delete, m_rename, m_properties });
    file->addSeparator();
    file->addAction(make(tr("New &Tab"), "", QKeySequence(Qt::CTRL | Qt::Key_T), [this] { OpenTab(Here()); }));
    file->addAction(make(tr("New Wi&ndow"), "", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), [this] { (new MainWindow(Here()))->show(); }));
    auto* closeTab = make(tr("C&lose Tab"), "", QKeySequence(Qt::CTRL | Qt::Key_W), [this] { CloseTab(m_tabBar->currentIndex()); });
    file->addAction(closeTab);
    connect(file, &QMenu::aboutToShow, closeTab, [this, closeTab] { closeTab->setVisible(m_tabBar->count() > 1); });
    connect(file, &QMenu::aboutToHide, closeTab, [closeTab] { closeTab->setVisible(true); }); // for its key
    file->addAction(make(tr("&Close"), "", QKeySequence(Qt::ALT | Qt::Key_F4), [this] { close(); }));
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addActions({ m_undo, m_redo });
    edit->addSeparator();
    edit->addActions({ m_cut, m_copy, m_paste, m_copyPath });
    edit->addSeparator();
    edit->addActions({ m_copyTo, m_moveTo });
    edit->addSeparator();
    edit->addAction(m_selectAll);
    edit->addAction(make(tr("&Invert Selection"), "", {}, [this] {
        auto const root = m_icons->rootIndex();
        QItemSelection const all(m_model->index(0, 0, root), m_model->index(m_model->rowCount(root) - 1, m_model->columnCount() - 1, root));
        m_selection->select(all, QItemSelectionModel::Toggle);
    }));
    auto* view = menuBar()->addMenu(tr("&View"));
    if (m_isVista) {
        view->addActions({ status, m_showNavigation, m_showDetails, m_showPreview });
    } else {
        view->addMenu(bars);
        view->addAction(status);
        view->addMenu(panes);
    }
    view->addSeparator();
    view->addActions(ViewsInOrder());
    view->addSeparator();
    auto* go = view->addMenu(tr("G&o To"));
    go->addActions({ m_back, m_forward, m_up });
    go->addSeparator();
    go->addAction(m_home);
    go->addAction(make(tr("My &Computer"), "my-computer", {}, [this] { Navigate(ComputerPlace); }));
    go->addAction(make(tr("Control &Panel"), "control-panel", {}, [this] { Navigate(ControlPlace); }));
    go->addAction(make(tr("Recycle &Bin"), "user-trash", QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_T), [this] { Navigate(TrashPlace); }));
    go->addAction(make(tr("&Address..."), "", QKeySequence(Qt::CTRL | Qt::Key_L), [this] { m_isVista ? m_navigation->Address().Edit() : m_address->Edit(); }));
    view->addAction(refresh);
    auto* favorites = menuBar()->addMenu(tr("F&avorites"));
    connect(favorites, &QMenu::aboutToShow, this, [this, favorites] { FillFavorites(*favorites); });
    auto* tools = menuBar()->addMenu(tr("&Tools"));
    tools->addAction(m_searchHere);
    tools->addSeparator();
    tools->addAction(m_showHidden);
    tools->addSeparator();
    tools->addAction(make(tr("Folder &Options..."), "", {}, [this] { ShowFolderOptions(this, [this](bool all) { ApplyView(all); }); }));
    auto* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&About Vitre32"), this, [this] {
        CreateAboutDialog(this)->open();
    });
}

void MainWindow::CreateToolBars()
{
    auto* lines = new BandLines(menuBar(), false);
    if (auto const picture = ImportedBitmap(BarButton::IsLarge() ? "Flag" : "Throbber"); !picture.isNull()) {
        QPixmap box(BandLines::FlagWidth, 22);
        box.fill(BarButton::IsLarge() ? QColor(Qt::white) : picture.toImage().pixelColor(0, 0));
        QPainter painter(&box);
        painter.drawPixmap(8, 0, picture, 0, 0, 22, 22);
        painter.end();
        lines->SetFlag(box);
    }
    // The style paints one picture behind all of them.
    if (ThemeWatcher::Instance().Current().GetSkin())
        setProperty("vitreRebar", 24 + BarButton::HeightOf(true) + 22);
    menuBar()->setProperty("vitreMenuBand", true); // its items are wider: see VitreStyle

    auto* tools = m_tools = addToolBar(tr("Standard Buttons"));
    tools->setObjectName(QStringLiteral("tools"));
    tools->setMovable(false);
    tools->setIconSize({ 16, 16 });
    tools->setProperty("vitreNoMargins", true); // for the style, which is asked again later
    tools->layout()->setContentsMargins(0, 0, 0, 0);
    tools->layout()->setSpacing(0);
    new BandLines(tools, false, BarButton::HeightOf(true));
    auto* grip = new QWidget;
    grip->setFixedSize(BandLines::IsSkinned() ? (ThemeWatcher::Instance().Current().GetSkin() ? 3 : 0) : BandLines::Left + 1, 24);
    tools->addWidget(grip);
    auto const add = [tools](QAction* action, char const* icon, char const* fallback, bool withText) {
        auto* button = new BarButton(withText, true);
        button->setDefaultAction(action);
        // The menus show the smaller icons of the actions.
        QObject::connect(action, &QAction::changed, button, [button, icon, fallback] { button->setIcon(Launcher::ToolbarIcon(icon, fallback)); });
        button->setIcon(Launcher::ToolbarIcon(icon, fallback));
        tools->addWidget(button);
        return button;
    };
    auto const withHistory = [this](QToolButton* button, int direction) {
        auto* menu = new QMenu(button);
        button->setPopupMode(QToolButton::MenuButtonPopup);
        button->setMenu(menu);
        connect(menu, &QMenu::aboutToShow, this, [this, menu, direction] {
            menu->clear();
            for (int step = direction, i = 0; i < 9 && m_position + step >= 0 && m_position + step < m_history.size(); step += direction, ++i)
                menu->addAction(NameOfPlace(m_history.at(m_position + step)), this, [this, step] { GoInHistory(step); });
        });
    };
    withHistory(add(m_back, "back", "go-previous", true), -1);
    withHistory(add(m_forward, "forward", "go-next", false), 1);
    add(m_up, "up", "go-up", false);
    tools->addWidget(new BarSeparator);
    add(m_showCompanion ? m_showCompanion : m_searchHere, "search", "system-search", true)->setText(tr("Search"));
    add(m_showFolders, "folders", "folder", true);
    // Windows XP shows fewer of them.
    bool const isLarge = BarButton::IsLarge();
    auto* history = new BarButton(true, true);
    history->setText(tr("History"));
    history->HideArrow();
    history->setIcon(Launcher::ToolbarIcon("history", "document-open-recent"));
    history->setToolTip(tr("History"));
    history->setPopupMode(QToolButton::InstantPopup);
    auto* places = new QMenu(history);
    history->setMenu(places);
    connect(places, &QMenu::aboutToShow, this, [this, places] {
        places->clear();
        for (int i = int(m_history.size()) - 1; i >= 0 && i >= m_history.size() - 15; --i)
            places->addAction(IconOfPlace(m_history[i]), NameOfPlace(m_history[i]), this, [this, step = i - m_position] { GoInHistory(step); });
    });
    if (isLarge)
        history->hide();
    else
        tools->addWidget(history);
    tools->addWidget(new BarSeparator);
    if (!isLarge) {
        add(m_moveTo, "move-to", "edit-cut", false);
        add(m_copyTo, "copy-to", "edit-copy", false);
    }
    // Windows does not gray these out when there is nothing to do.
    auto const always = [this, tools](QAction* action) {
        auto* copy = new QAction(action->toolTip(), tools);
        connect(action, &QAction::changed, copy, [copy, action] { copy->setToolTip(action->toolTip()); });
        connect(copy, &QAction::triggered, action, &QAction::trigger);
        return copy;
    };
    if (!isLarge) {
        add(always(m_trash), "delete", "edit-delete", false);
        add(always(m_undo), "undo", "edit-undo", false);
        tools->addWidget(new BarSeparator);
    }
    auto* views = new BarButton(false, true);
    views->setIcon(Launcher::ToolbarIcon("views", "view-list-icons"));
    views->setToolTip(tr("Views"));
    views->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(views);
    menu->addActions(ViewsInOrder());
    views->setMenu(menu);
    tools->addWidget(views);

    setContextMenuPolicy(Qt::NoContextMenu); // which could hide the toolbars
    addToolBarBreak();
    auto* location = m_location = addToolBar(tr("Address Bar"));
    location->setMovable(false);
    m_address = new AddressBar;
    m_address->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_addressAction = location->addWidget(m_address);
    location->setProperty("vitreNoMargins", true); // for the style, which is asked again later
    location->layout()->setContentsMargins(0, 0, 0, 0);
    new BandLines(location, true);
    connect(m_address, &AddressBar::Chosen, this, [this](QString const& path) {
        if (path != ComputerPlace && path != ControlPlace && path != TrashPlace && !QFileInfo::exists(path)) {
            QMessageBox::critical(this, tr("Address Bar"), tr("Cannot find \"%1\". Make sure the path is correct.").arg(path));
            m_address->SetPath(Here(), NameOfCategory(m_path == ControlPlace ? m_category : QString()));
        } else {
            Navigate(path);
        }
    });
}

// Beside the address, or alone in its row if that is hidden
void MainWindow::MakeSearchBar()
{
    if (m_searchBar)
        return;
    auto* content = new QWidget;
    content->setFixedHeight(BarButton::IsLarge() ? 22 : BandLines::Height + BandLines::Below);
    auto* row = new QHBoxLayout(content);
    row->setContentsMargins(4, 0, 6, BarButton::IsLarge() ? 0 : BandLines::Below);
    row->setSpacing(4);
    auto* label = new QLabel(tr("Search"));
    label->setEnabled(!BarButton::IsLarge() || !ThemeWatcher::Instance().Current().GetSkin()); // it only looks like that
    label->setContentsMargins(0, 1, 0, 0);
    row->addWidget(label);
    m_searchText = new QLineEdit;
    m_searchText->setFixedSize(170, 22);
    m_searchText->setClearButtonEnabled(true);
    m_searchText->setAccessibleName(tr("Search"));
    row->addWidget(m_searchText, 0, Qt::AlignBottom);
    content->setFixedWidth(content->sizeHint().width()); // the address gets the rest
    m_searchBar = m_location->addWidget(content);
    auto* wait = new QTimer(this); // until the user has typed more
    wait->setSingleShot(true);
    wait->setInterval(FileIndex::IsPossible() ? 60 : 250);
    connect(wait, &QTimer::timeout, this, [this] { Search(m_searchText->text()); });
    connect(m_searchText, &QLineEdit::textChanged, wait, qOverload<>(&QTimer::start));
    connect(m_searchText, &QLineEdit::returnPressed, this, [this, wait] {
        wait->stop();
        Search(m_searchText->text());
    });
}

// Kept in the settings file as [Favorites] Place1 and so on.
void MainWindow::FillFavorites(QMenu& menu)
{
    menu.clear();
    if (m_isVista) {
        // The same as at the left
        auto const here = Here();
        bool const known = Favorites::Has(here);
        auto* change = menu.addAction(known ? tr("&Remove from Favorites") : tr("&Add to Favorites"), this, [this, known, here] {
            known ? Favorites::Remove(here) : Favorites::Add({ here });
            UpdateLinks();
        });
        change->setEnabled(known || Favorites::CanBe(here));
        menu.addSeparator();
        for (auto const& entry : Favorites::All()) {
            if (Favorites::CanBe(entry.place))
                menu.addAction(entry.Icon(), entry.Name().replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, place = entry.place] { Navigate(place); });
        }
        return;
    }
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    QStringList places;
    for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i)
        places << QString::fromStdString(*place);
    auto const save = [](QStringList const& all) {
        auto file = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        for (int i = 1; file.Get("Favorites", "Place" + std::to_string(i)); ++i)
            file.Remove("Favorites", "Place" + std::to_string(i));
        for (int i = 0; i < all.size(); ++i)
            file.Set("Favorites", "Place" + std::to_string(i + 1), all[i].toStdString());
        file.Save(XdgPaths::SettingsFile());
    };
    bool const known = places.contains(m_path);
    menu.addAction(known ? tr("&Remove from Favorites") : tr("&Add to Favorites"), this, [this, known, places, save]() mutable {
        known ? void(places.removeAll(m_path)) : places.append(m_path);
        save(places);
    });
    menu.addSeparator();
    for (auto const& place : places)
        menu.addAction(IconOfPlace(place), NameOfPlace(place), this, [this, place] { Navigate(place); });
    if (places.isEmpty())
        menu.addAction(tr("(Empty)"))->setEnabled(false);
}

QAbstractItemView* MainWindow::CurrentView() const { return qobject_cast<QAbstractItemView*>(m_views->currentWidget()); }

QList<QAction*> MainWindow::ViewsInOrder() const
{
    auto const all = m_viewActions->actions();
    if (!HasTiles())
        return all;
    return { all[s_tiles + 2], all[s_tiles + 1], all[s_tiles], all[0], all[2], all[1] };
}

void MainWindow::SetView(int number, bool settingsChanged)
{
    if (m_tiles && number >= s_tiles)
        m_tiles->SetLook(number == s_tiles ? FileTiles::Look::Tiles : number == s_tiles + 1 ? FileTiles::Look::Thumbnails : FileTiles::Look::Filmstrip);
    m_viewActions->actions().at(number)->setChecked(true);
    if (m_vistaIcons && number != ViewsPopup::Details && number != ViewsPopup::List)
        m_vistaIcons->SetSize(number == ViewsPopup::Tiles ? VistaIcons::Size::Tiles : VistaIcons::Size(number));
    if (m_grouped && number == ViewsPopup::Details)
        m_grouped->ShowDetails();
    else if (m_grouped)
        m_grouped->ShowIcons(number == ViewsPopup::Tiles ? VistaIcons::Size::Tiles : number == ViewsPopup::List ? VistaIcons::Size::Small : VistaIcons::Size(number));
    if (!IsVirtual() && !IsSearching())
        m_views->setCurrentIndex(PageOfView());
    if (settingsChanged)
        SaveView();
    if (m_isVista)
        UpdateCommands();
    m_views->currentWidget()->setFocus();
}

// Which of the views shows files that way
int MainWindow::PageOfView() const
{
    int const number = int(m_viewActions->actions().indexOf(m_viewActions->checkedAction()));
    if (m_tiles && number >= s_tiles)
        return m_views->indexOf(m_tiles);
    if (!m_isVista)
        return number;
    if (m_grouped && (m_grouped->Groups() != GroupBy::None || m_grouped->HasFolders()))
        return m_views->indexOf(m_grouped);
    return number == ViewsPopup::Details ? 1 : number == ViewsPopup::List ? 2 : 0;
}

// Location

QString MainWindow::Here() const
{
    if (IsLibrary())
        return ControlPlace + m_library->Page();
    return m_path == ControlPlace ? m_path + m_category : m_path;
}

bool MainWindow::IsLibrary() const { return m_library && m_library->SaveFolder() == m_path; }

bool MainWindow::IsVirtual() const { return m_path == ComputerPlace || m_path == ControlPlace || m_path == TrashPlace; }

QString MainWindow::ParentOf(QString const& path) const
{
    if (path == QLatin1String("/") || path == ControlPlace || path == TrashPlace || path == WineDrive())
        return ComputerPlace;
    auto parent = QFileInfo(path).absolutePath();
    while (!QFileInfo(parent).isDir())
        parent = QFileInfo(parent).absolutePath();
    return parent;
}

// What is mounted, and what isn't
QStringList MainWindow::DrivesNow() const
{
    QStringList drives;
    for (auto const& volume : Volumes())
        drives << volume.path;
    for (auto const& drive : m_unmounted->All())
        drives << UnmountedDrives::PlaceOf(drive) + drive.name;
    return drives;
}

void MainWindow::MountDrive(QString const& place, bool opens)
{
    auto const* found = m_unmounted->Find(place);
    if (!found)
        return;
    auto drive = *found; // the list changes meanwhile
    if (drive.isEmpty) {
        auto const disc = UnmountedDrives::AskForDisc(drive, this);
        if (!disc)
            return;
        // Something else may have been quicker.
        if (disc->isEmpty) {
            for (auto const& place : UnmountedDrives::FindDiscs()) {
                if (QStorageInfo(place).device() == drive.device.toLocal8Bit()) {
                    OpenFolder(place);
                    return;
                }
            }
            ShowComputer();
            drive.isEmpty = false;
        } else {
            drive = *disc;
        }
    }
    if (drive.isAudio) {
        UnmountedDrives::PlayDisc(drive.device, this);
        return;
    }
    if (drive.isOptical && drive.fileSystem.isEmpty()) {
        QMessageBox::information(this, windowTitle(), tr("The disc in %1 has no files that can be shown. It may be empty or damaged.").arg(drive.name));
        return;
    }
    if (auto const path = UnmountedDrives::Mount(drive, this); path.isEmpty())
        return;
    else if (opens)
        OpenFolder(path);
    else if (m_path == ComputerPlace)
        ShowComputer();
}

void MainWindow::ShowComputer()
{
    m_drivesShown = DrivesNow();
    m_computerModel->clear();
    auto const add = [this](QIcon const& icon, QString const& name, QString const& path, QString const& group = {}) {
        auto* item = new QStandardItem(icon, name);
        item->setData(group, TileView::GroupRole);
        item->setEditable(false);
        item->setData(path, Qt::UserRole);
        m_computerModel->appendRow(item);
    };
    auto const addUnmounted = [this, &add](bool isRemovable) {
        for (auto const& drive : m_unmounted->All()) {
            // udisks may tell of it a moment later than the kernel.
            if (drive.isRemovable != isRemovable)
                continue;
            add(QIcon::fromTheme(drive.isAudio ? QStringLiteral("media-optical-audio") : drive.isOptical ? QStringLiteral("drive-optical") : drive.isRemovable ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk"), QIcon::fromTheme(QStringLiteral("drive-harddisk"))),
                drive.name, UnmountedDrives::PlaceOf(drive), isRemovable ? tr("Devices with Removable Storage") : tr("Hard Disk Drives"));
            auto* item = m_computerModel->item(m_computerModel->rowCount() - 1);
            item->setData(-1.0, TileView::UsedRole);
            if (drive.isOptical && drive.fileSystem.isEmpty())
                continue;
            item->setData(tr("%1, not mounted").arg(InfoPanel::ThreeDigits(drive.size)), TileView::DetailRole);
            item->setToolTip(tr("Not mounted. Open it to see its files."));
        }
    };
    if (m_isVista) {
        for (auto const& volume : Volumes()) {
            bool const canGo = volume.path.startsWith(QLatin1String("/run/media/")) || volume.path.startsWith(QLatin1String("/media/")) || DiscImage::CanUnmount(volume.path);
            add(volume.icon, volume.name, volume.path, canGo ? tr("Devices with Removable Storage") : tr("Hard Disk Drives"));
            auto* item = m_computerModel->item(m_computerModel->rowCount() - 1);
            item->setData(tr("%1 free of %2").arg(InfoPanel::ThreeDigits(volume.free), InfoPanel::ThreeDigits(volume.total)), TileView::DetailRole);
            item->setData(volume.total > 0 ? 1 - double(volume.free) / double(volume.total) : -1.0, TileView::UsedRole);
        }
        addUnmounted(false);
        addUnmounted(true);
        m_computerModel->sort(0); // by group, then
        m_computerModel->setSortRole(TileView::GroupRole);
        m_computerModel->sort(0, Qt::DescendingOrder);
    } else if (qobject_cast<TileView*>(m_computer)) {
        auto const files = tr("Files Stored on This Computer");
        auto const documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        add(QIcon::fromTheme(QStringLiteral("folder")), tr("%1's Documents").arg(qEnvironmentVariable("USER")), documents, files);
        if (documents != QDir::homePath())
            add(QIcon::fromTheme(QStringLiteral("folder")), tr("%1's Files").arg(qEnvironmentVariable("USER")), QDir::homePath(), files);
        for (bool const isRemovable : { false, true }) {
            for (auto const& volume : Volumes()) {
                bool const canGo = volume.path.startsWith(QLatin1String("/run/media/")) || volume.path.startsWith(QLatin1String("/media/")) || DiscImage::CanUnmount(volume.path);
                if (canGo == isRemovable)
                    add(volume.icon, volume.name, volume.path, isRemovable ? tr("Devices with Removable Storage") : tr("Hard Disk Drives"));
            }
            addUnmounted(isRemovable);
        }
    } else {
        for (auto const& volume : Volumes())
            add(volume.icon, volume.name, volume.path);
        addUnmounted(false);
        addUnmounted(true);
        add(IconOfPlace(ControlPlace), NameOfPlace(ControlPlace), ControlPlace);
    }
    m_selection->clear();
    m_views->setCurrentWidget(m_computer);
}

// Those of Windows XP, in its order: down the first column, and then the second
static constexpr struct {
    char const* id;
    char const* name;
    char const* icon;
    std::array<char const*, 6> programs;
} s_categories[] = {
    { "appearance", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Appearance and Themes"), "category-appearance", { "DisplaySettings", "TaskbarSettings", "Fonts", "BootScreen" } },
    { "hardware", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Printers and Other Hardware"), "category-hardware", { "MouseSettings", "TabletSettings", "KeyboardSettings", "cups", "printer" } },
    { "network", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Network and Internet Connections"), "category-network", { "NetworkConnections", "nm-", "bluetooth", "blueman" } },
    { "users", QT_TRANSLATE_NOOP("Vitre::MainWindow", "User Accounts"), "system-users", { "UserAccounts" } },
    { "programs", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Add or Remove Programs"), "add-remove-programs", { "PackageManager", "DefaultPrograms" } },
    { "regional", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Date, Time, Language, and Regional Options"), "category-regional", { "ClockSettings", "RegionalOptions" } },
    { "sounds", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Sounds, Speech, and Audio Devices"), "category-sounds", { "SoundSettings", "VolumeMixer", "pavucontrol" } },
    { "accessibility", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Accessibility Options"), "preferences-desktop-accessibility", { "AccessibilityOptions" } },
    { "performance", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Performance and Maintenance"), "category-performance", { "SystemProperties", "SystemMonitor", "PowerOptions" } },
    { "security", QT_TRANSLATE_NOOP("Vitre::MainWindow", "Security Center"), "security-center", { "SecurityCenter" } },
};

QString MainWindow::CategoryOf(DesktopEntry const& entry)
{
    auto const id = QString::fromStdString(entry.id);
    for (auto const& category : s_categories) {
        for (auto const* program : category.programs) {
            if (program && id.contains(QLatin1String(program), Qt::CaseInsensitive))
                return QLatin1String(category.id);
        }
    }
    return QLatin1String(entry.HasCategory("HardwareSettings") || entry.HasCategory("Printing") ? "hardware" : entry.HasCategory("Network") ? "network" : "performance");
}

Connection const* MainWindow::ChosenConnection() const
{
    auto const chosen = m_connections->selectionModel()->selectedIndexes();
    for (auto const& connection : m_connectionWatcher->All()) {
        if (!chosen.isEmpty() && connection.adapter == chosen.first().data(Qt::UserRole).toString())
            return &connection;
    }
    return nullptr;
}

void MainWindow::ShowConnections()
{
    auto const* before = ChosenConnection();
    auto const chosen = before ? before->adapter : QString();
    m_connectionModel->clear();
    for (auto const& connection : m_connectionWatcher->All()) {
        auto* item = new QStandardItem(connection.Icon(), connection.title);
        item->setData(connection.adapter, Qt::UserRole);
        item->setData(Connection::GroupOf(connection.kind), TileView::GroupRole);
        item->setData(connection.State() + QLatin1Char('\n') + fontMetrics().elidedText(connection.device, Qt::ElideRight, 156), TileView::DetailRole);
        m_connectionModel->appendRow(item);
        if (connection.adapter == chosen)
            m_connections->selectionModel()->select(item->index(), QItemSelectionModel::ClearAndSelect);
    }
    m_connectionWatcher->SetIsRunning(true);
    m_views->setCurrentWidget(m_connections);
    UpdateStatus();
}

// Those that are a single program open that.
void MainWindow::OpenCategory(QString const& id)
{
    for (auto const& [category, name] : { std::pair { "users", "UserAccounts" }, { "programs", "PackageManager" }, { "security", "SecurityCenter" } }) {
        if (id != QLatin1String(category))
            continue;
        for (auto const& entry : m_launcher.Entries()) {
            if (QString::fromStdString(entry.id).contains(QLatin1String(name))) {
                m_launcher.Launch(entry);
                return;
            }
        }
        return;
    }
    Navigate(ControlPlace + id);
}

void MainWindow::ShowCategory()
{
    std::vector<DesktopEntry> programs;
    for (auto const& entry : m_launcher.Entries()) {
        if (entry.IsInControlPanel() && CategoryOf(entry) == m_category)
            programs.push_back(entry);
    }
    QList<CategoryPage::Link> links;
    for (auto const& entry : programs)
        links << CategoryPage::Link { Launcher::IconFor(&entry), QString::fromStdString(entry.name), QString::fromStdString(entry.comment), [this, entry] { m_launcher.Launch(entry); } };
    m_shownCategory = PanelCategory::Of(m_category, links, { m_launcher, [this](QString const& page) { OpenCategory(page); }, [this] { ShowFolderOptions(this, [this](bool all) { ApplyView(all); }); } });
    for (auto const& category : s_categories) {
        if (m_category == QLatin1String(category.id))
            m_categoryPage->Show(tr(category.name), QIcon::fromTheme(QLatin1String(category.icon)), m_shownCategory.tasks, m_shownCategory.programs);
    }
    m_selection->clear();
    m_views->setCurrentWidget(m_categoryPage);
}

static bool IsCategory(QString const& id)
{
    return id == ConnectionsPage || std::ranges::any_of(s_categories, [&](auto const& category) { return id == QLatin1String(category.id); });
}

QString MainWindow::NameOfCategory(QString const& id)
{
    if (id == ConnectionsPage)
        return tr("Network Connections");
    for (auto const& category : s_categories) {
        if (id == QLatin1String(category.id))
            return tr(category.name);
    }
    return {};
}

static bool HasClassicControlPanel() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ClassicControlPanel").value_or(false); }

void MainWindow::ShowCategories()
{
    m_categoryModel->clear();
    for (auto const& category : s_categories) {
        // Those of the usual icons are too small.
        auto icon = QIcon::fromTheme(QLatin1String(category.icon));
        auto* item = new QStandardItem(icon.isNull() ? QIcon::fromTheme(QStringLiteral("control-panel")) : icon, tr(category.name));
        item->setEditable(false);
        item->setToolTip(tr(category.name));
        item->setData(QLatin1String(category.id), Qt::UserRole);
        m_categoryModel->appendRow(item);
    }
    m_selection->clear();
    m_views->setCurrentWidget(m_categories);
}

void MainWindow::ShowControlPanel()
{
    if (m_isVista && (!HasClassicControlPanel() || !m_category.isEmpty())) {
        m_selection->clear();
        m_pages->SetPage(m_category);
        m_views->setCurrentWidget(m_pages);
        return;
    }
    if (TaskPane::IsAvailable() && !HasClassicControlPanel() && m_category.isEmpty()) {
        ShowCategories();
        return;
    }
    if (m_categoryPage && !m_category.isEmpty()) {
        m_category == ConnectionsPage ? ShowConnections() : ShowCategory();
        return;
    }
    std::vector<DesktopEntry> programs;
    for (auto const& entry : m_launcher.Entries()) {
        if (entry.IsInControlPanel() && (m_category.isEmpty() || CategoryOf(entry) == m_category))
            programs.push_back(entry);
    }
    std::sort(programs.begin(), programs.end(), [](auto const& a, auto const& b) {
        return QString::fromStdString(a.name).localeAwareCompare(QString::fromStdString(b.name)) < 0;
    });
    m_controlModel->clear();
    for (auto const& entry : programs) {
        auto* item = new QStandardItem(Launcher::IconFor(&entry), QString::fromStdString(entry.name));
        item->setEditable(false);
        item->setToolTip(QString::fromStdString(entry.comment));
        item->setData(QString::fromStdString(entry.id), Qt::UserRole);
        m_controlModel->appendRow(item);
    }
    m_selection->clear();
    m_views->setCurrentWidget(m_isVista ? m_classicControl : m_control);
}

void MainWindow::ShowTrash()
{
    m_selection->clear();
    m_trashView->Load();
    m_views->setCurrentWidget(m_trashView);
    m_trashView->setFocus();
}

void MainWindow::Navigate(QString const& wanted, bool remember)
{
    // Among the favorites
    if (Launcher::IsLauncher(QFileInfo(wanted))) {
        m_launcher.OpenFile(QFileInfo(wanted));
        return;
    }
    // Libraries and the like are only called pages.
    if (wanted.startsWith(ControlPlace) && !(m_isVista && ControlPages::IsElsewhere(wanted.mid(ControlPlace.size())))) {
        if (Restrictions::Refuses("NoControlPanel", this)) {
            if (m_path.isEmpty())
                Navigate(ComputerPlace, remember);
            return;
        }
    }
    if (isVisible() && wanted != Here())
        Sound::Play("Navigating");
    if (m_connectionWatcher)
        m_connectionWatcher->SetIsRunning(false);
    EndSearch();
    if (m_searchText) {
        QSignalBlocker const quiet(m_searchText);
        m_searchText->clear();
    }
    // Its files are those of its folders. One without any has a page that says so.
    auto library = m_isVista && XdgPaths::IsSince("7") && wanted.startsWith(ControlPlace) ? Library::FindPage(wanted.mid(ControlPlace.size())) : std::nullopt;
    if (library && library->SaveFolder().isEmpty())
        library.reset();
    // What is opened in a library stays a part of it.
    if (!library && m_library && std::ranges::any_of(m_library->folders, [&](auto const& folder) { return wanted.startsWith(folder + QLatin1Char('/')); }))
        library = m_library;
    m_library = library;
    bool const isControl = !library && wanted != ComputerPlace && wanted != TrashPlace && (wanted == ControlPlace || ((m_isVista || m_categoryPage) && wanted.startsWith(ControlPlace)));
    if (wanted == ComputerPlace || isControl || wanted == TrashPlace) {
        m_path = isControl ? ControlPlace : wanted;
        m_category = isControl ? wanted.mid(ControlPlace.size()) : QString();
        if (!m_category.isEmpty() && !(m_isVista ? ControlPages::Exists(m_category) : IsCategory(m_category)))
            m_category.clear();
        m_toSelect.clear();
        if (remember) {
            m_history = m_history.mid(0, m_position + 1);
            if (m_history.isEmpty() || m_history.last() != wanted)
                m_history << wanted;
            m_position = int(m_history.size()) - 1;
        }
        wanted == ComputerPlace ? ShowComputer() : isControl ? ShowControlPanel() : ShowTrash();
        LocationChanged();
        if (isControl && m_tasks)
            m_tasks->Unfold();
        return;
    }
    bool const isLibrary = wanted.startsWith(ControlPlace) && library;
    auto path = isLibrary ? library->SaveFolder() : QDir::cleanPath(QFileInfo(wanted.isEmpty() ? QDir::homePath() : wanted).absoluteFilePath());
    QString file;
    if (!QFileInfo(path).isDir()) {
        file = path;
        path = ParentOf(path);
    }
    if (QFileInfo const info(path); !info.isReadable() || !info.isExecutable()) {
        // The window needs a place first.
        if (RootFiles::IsNeededToRead(path))
            QTimer::singleShot(0, this, [this, path] { RootFiles::OpenWindow(this, path); });
        else
            QMessageBox::warning(this, tr("Explorer"), tr("You are not allowed to open \"%1\".").arg(path));
        m_library.reset();
        if (!m_path.isEmpty()) {
            LocationChanged(); // selects the old one in the tree again
            return;
        }
        path = QDir::homePath();
    }
    m_path = path;
    if (m_isVista)
        m_category.clear();
    m_toSelect.clear();
    if (remember) {
        m_history = m_history.mid(0, m_position + 1);
        if (auto const place = Here(); m_history.isEmpty() || m_history.last() != place)
            m_history << place;
        m_position = int(m_history.size()) - 1;
    }
    if (m_navigation) {
        // Until the model says that it has read the folder, which it did before if it knows it
        m_navigation->Address().Finish(true);
        if (auto const known = m_model->index(path); m_model->canFetchMore(known) || m_model->rowCount(known) == 0)
            m_navigation->Address().Begin();
    }
    auto const root = m_model->setRootPath(path);
    m_selection->clear();
    m_fitColumns = true;
    m_icons->setRootIndex(root);
    m_table->setRootIndex(root);
    m_list->setRootIndex(root);
    if (m_tiles) {
        m_tiles->setRootIndex(root);
        SetBackground();
    }
    if (m_grouped) {
        m_grouped->setRootIndex(root);
        m_grouped->SetIsLibrary(IsLibrary());
        if (auto const folders = IsLibrary() ? m_library->Existing() : QStringList(); folders.size() > 1) {
            QList<QModelIndex> places { root };
            for (auto const& folder : folders) {
                if (folder == path)
                    continue;
                places << m_model->index(folder);
                if (m_model->canFetchMore(places.last()))
                    m_model->fetchMore(places.last());
            }
            m_grouped->SetFolders(places);
        }
        LoadGroups();
    }
    LoadView();
    m_views->setCurrentIndex(PageOfView());
    LocationChanged();
    if (!file.isEmpty())
        SelectWhenListed(file);
}

void MainWindow::GoInHistory(int step)
{
    int const position = m_position + step;
    if (position < 0 || position >= m_history.size())
        return;
    m_position = position;
    Navigate(m_history.at(position), false);
}

MainWindow::~MainWindow() = default;

static QString PageName(QString const& page) { return QStringLiteral("ControlPanel") + QString::fromLatin1(QUrl::toPercentEncoding(page)); }

bool MainWindow::IsShown(QString const& place)
{
    auto const page = place.mid(ControlPlace.size());
    return XdgPaths::IsSince("Vista") && !ControlPages::IsElsewhere(page) && !OnlyOne(PageName(page)).Start();
}

// The compositor and the taskbar take the icon of a window from the program that it says
// it is. Windows XP shows that of the place.
static QString ProgramOf(QString const& path)
{
    if (XdgPaths::Edition() == "XP") {
        if (path == ComputerPlace)
            return QStringLiteral("org.vitre32.MyComputer");
        if (path == TrashPlace)
            return QStringLiteral("org.vitre32.RecycleBin");
        if (path == QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) && path != QDir::homePath())
            return QStringLiteral("org.vitre32.MyDocuments");
    }
    return QStringLiteral("org.vitre32.FileManager");
}

void MainWindow::LocationChanged()
{
    SetWindowProgram(*this, m_path == ControlPlace && !ControlPages::IsElsewhere(m_category) ? QStringLiteral("org.vitre32.ControlPanel") : ProgramOf(m_path));
    setWindowTitle(RootFiles::IsWindow() ? tr("%1 (Administrator)").arg(NameOfPlace(m_path)) : NameOfPlace(IsLibrary() ? Here() : m_path));
    if (m_categoryPage && !m_category.isEmpty())
        setWindowTitle(NameOfCategory(m_category));
    setWindowIcon(m_path == ControlPlace || m_path == TrashPlace || TaskPane::IsAvailable() || m_isVista ? IconOfPlace(IsLibrary() || m_category == QLatin1String("Libraries") || m_category.startsWith(QLatin1String("Library-")) ? Here() : m_path) : QIcon::fromTheme(QStringLiteral("system-file-manager")));
    for (auto* action : m_fileOnly)
        action->setVisible(m_path != TrashPlace);
    m_delete->setVisible(m_path != TrashPlace);
    for (auto* action : m_trashOnly)
        action->setVisible(m_path == TrashPlace);
    if (m_isVista) {
        if (!m_category.isEmpty())
            setWindowTitle(m_category.front().isUpper() ? ControlPages::NameOf(m_category) : tr("Control Panel\\%1").arg(ControlPages::NameOf(m_category)));
        m_navigation->Address().SetPath(Here(), m_library);
        if (XdgPaths::IsSince("7"))
            m_navigation->Search().SetPlace(!m_category.isEmpty() && (ControlPages::IsElsewhere(m_category) || m_category.startsWith(QLatin1String("Fonts"))) ? ControlPages::NameOf(m_category) : NameOfPlace(IsLibrary() ? Here() : m_path));
        QStringList earlier;
        for (auto const& place : m_history) {
            if (!earlier.contains(place))
                earlier.prepend(place);
        }
        m_navigation->Address().SetHistory(earlier.mid(0, 15));
        m_navigation->Search().Clear();
        FitVista();
    } else {
        m_address->SetPath(Here(), NameOfCategory(m_path == ControlPlace ? m_category : QString()));
    }
    auto const name = m_isVista && m_path == ControlPlace && !ControlPages::IsElsewhere(m_category) ? PageName(m_category) : QString();
    if (name != m_shownName) {
        m_shownName = name;
        m_shownPage.reset();
        if (!name.isEmpty()) {
            m_shownPage = std::make_unique<OnlyOne>(name);
            if (!m_shownPage->Claim())
                m_shownPage.reset();
        }
    }
    if (m_shownPage)
        m_shownPage->SetTitle(windowTitle());
    NameTab(m_tabBar->currentIndex(), IsLibrary() ? Here() : m_path);
    ShowLibraryBar();
    auto const index = m_folders->IndexOf(m_path);
    {
        QSignalBlocker const blocker(m_tree->selectionModel());
        m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    }
    for (auto parent = index.parent(); parent.isValid(); parent = parent.parent())
        m_tree->expand(parent);
    // Once the directories above it have been read.
    QTimer::singleShot(150, this, [this, path = m_path] {
        if (path == m_path)
            m_tree->scrollTo(m_folders->IndexOf(path));
    });
    m_tree->viewport()->update();
    UpdateActions();
    UpdateStatus();
}

void MainWindow::SelectFiles(QStringList const& files)
{
    m_alsoSelect = files.mid(1);
    SelectWhenListed(files.value(0));
}

void MainWindow::SelectWhenListed(QString const& path)
{
    auto const index = m_model->index(path);
    if (!index.isValid() || (index.parent() != m_icons->rootIndex() && !(IsLibrary() && m_library->folders.contains(m_model->filePath(index.parent()))))) {
        m_toSelect = path;
        return;
    }
    m_toSelect.clear();
    m_selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    for (auto const& other : std::exchange(m_alsoSelect, {})) {
        if (auto const row = m_model->index(other); row.isValid() && row.parent() == index.parent())
            m_selection->select(row, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    CurrentView()->scrollTo(index);
    if (std::exchange(m_editSelected, false))
        Rename();
}

// Files

QStringList MainWindow::Selection() const
{
    if (IsSearching())
        return m_results->Selection();
    QStringList paths;
    for (auto const& index : m_selection->selectedIndexes()) {
        if (index.column() == 0)
            paths << m_model->filePath(index);
    }
    return paths;
}

// In this window, unless the user wants one for each.
void MainWindow::OpenFolder(QString const& path)
{
    if (!m_options.ownWindow) {
        Navigate(path);
        return;
    }
    Sound::Play("Navigating");
    (new MainWindow(path))->show();
}

void MainWindow::ApplyOptions()
{
    m_options = FolderOptions::Load();
    // Read by VitreStyle
    for (auto* view : m_views->findChildren<QAbstractItemView*>())
        view->setProperty("vitreSingleClick", m_options.singleClick);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("FileManager", "ShowDotfiles").value_or(false) != m_showHidden->isChecked())
        m_showHidden->trigger();
    FitInfo();
    if (m_isVista) {
        UpdateLinks();
        // Another visual style may have no glass, and then the title comes back.
        if (windowHandle())
            SetGlass(*this, GlassKind::Window, HasVistaExplorer() && !IsClassicExplorer() ? QRect(0, 0, 1, NavigationBar::Height) : QRect());
    }
}

void MainWindow::Open(QModelIndex const& index) { Open(m_model->fileInfo(index)); }

void MainWindow::Open(QFileInfo const& file)
{
    if (file.isDir())
        OpenFolder(file.absoluteFilePath());
    else
        m_launcher.OpenFile(file); // or runs it
}

void MainWindow::Create(QString const& name, bool directory)
{
    QDir const dir(m_path);
    auto const unique = UniqueName(m_path, name);
    QFile file(dir.filePath(unique));
    if (RootFiles::IsNeededIn(m_path)) {
        if (auto const error = RootFiles(this, tr("change the folder \"%1\"").arg(m_path)).Make(dir.filePath(unique), directory); !error.isEmpty()) {
            if (!error.trimmed().isEmpty())
                QMessageBox::warning(this, tr("Explorer"), tr("\"%1\" could not be created: %2").arg(unique, error));
            return;
        }
    } else if (!(directory ? dir.mkdir(unique) : file.open(QIODevice::WriteOnly | QIODevice::NewOnly))) {
        QMessageBox::warning(this, tr("Explorer"), tr("\"%1\" could not be created.").arg(unique));
        return;
    }
    UndoHistory::Instance().Record(tr("New"), { { UndoHistory::Change::Kind::Appeared, dir.filePath(unique) } });
    // Let the user name it right away.
    m_editSelected = true;
    SelectWhenListed(dir.filePath(unique));
}

void MainWindow::Rename()
{
    if (auto const index = m_selection->currentIndex(); index.isValid())
        CurrentView()->edit(index.siblingAtColumn(0));
}

void MainWindow::RenameTo(QString const& path, QString const& name)
{
    auto const target = QFileInfo(path).absoluteDir().filePath(name);
    bool const isInside = m_path == path || m_path.startsWith(path + QLatin1Char('/'));
    QString error;
    if (RootFiles::IsNeededFor(path))
        error = RootFiles(this, tr("rename \"%1\"").arg(QFileInfo(path).fileName())).Move(path, target);
    else if (auto const errors = FileTransfer::MoveTo(path, target); !errors.isEmpty())
        error = errors.first();
    if (error.isEmpty() && isInside)
        Navigate(target + m_path.mid(path.size()));
    if (error.isEmpty())
        UndoHistory::Instance().Record(tr("Rename"), { { UndoHistory::Change::Kind::Moved, path, target } });
    else if (!error.trimmed().isEmpty())
        QMessageBox::warning(this, tr("Rename"), error);
}

void MainWindow::CopyToClipboard(bool cut) { CopyToClipboard(cut, Selection()); }

void MainWindow::CopyToClipboard(bool cut, QStringList const& files)
{
    FileClipboard::Set(files, cut);
}

void MainWindow::PasteOnceActive()
{
    connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* window) {
        if (window)
            QTimer::singleShot(100, this, &MainWindow::Paste);
    }, Qt::SingleShotConnection);
}

using FileClipboard::IsCut;

void MainWindow::ShowCut()
{
    QStringList files;
    if (auto const* data = QApplication::clipboard()->mimeData(); data && IsCut(*data)) {
        for (auto const& url : data->urls())
            files << url.toLocalFile();
    }
    if (!m_model->SetCut(files))
        return;
    for (auto* view : { static_cast<QAbstractItemView*>(m_icons), static_cast<QAbstractItemView*>(m_table), static_cast<QAbstractItemView*>(m_list), static_cast<QAbstractItemView*>(m_tiles), static_cast<QAbstractItemView*>(m_grouped) }) {
        if (view)
            view->viewport()->update();
    }
}

void MainWindow::Paste() { PasteInto(m_path); }

void MainWindow::PasteInto(QString const& directory)
{
    auto const* data = QApplication::clipboard()->mimeData();
    if (!data)
        return;
    QStringList files;
    for (auto const& url : data->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }
    if (files.isEmpty())
        return;
    bool const cut = IsCut(*data);
    FileOperation::Start(cut ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, directory);
    if (cut)
        QApplication::clipboard()->clear(); // they will be gone from there
}

void MainWindow::CopyOrMoveTo(bool move)
{
    auto const files = Selection();
    if (files.isEmpty())
        return;
    auto const target = QFileDialog::getExistingDirectory(this, move ? tr("Move To Folder") : tr("Copy To Folder"), m_path);
    if (!target.isEmpty())
        FileOperation::Start(move ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, target);
}

void MainWindow::Trash()
{
    if (m_path == TrashPlace) {
        m_trashView->DeleteSelected(); // for good, after a question
        return;
    }
    Trash(Selection());
}

void MainWindow::Trash(QStringList const& files)
{
    if (files.isEmpty() || (m_isVista && m_options.confirmsDelete && !ConfirmDelete(this, files, false)))
        return;
    QStringList failed;
    QList<UndoHistory::Change> changes;
    RootFiles root(this, tr("move files from \"%1\" to the Recycle Bin").arg(QFileInfo(files.first()).absolutePath()));
    auto const throwAway = [&](QString const& path) {
        if (QString inTrash; !QFile::moveToTrash(path, &inTrash))
            failed << QFileInfo(path).fileName();
        else if (!inTrash.isEmpty())
            changes.append({ UndoHistory::Change::Kind::Trashed, path, inTrash });
    };
    QStringList others; // which need the password
    QStringList own;
    for (auto const& path : files)
        (RootFiles::IsNeededFor(path) ? others : own) << path;
    if (m_isVista) {
        TransferDialog dialog(TransferDialog::Action::Recycle, QFileInfo(files.first()).absolutePath());
        dialog.Run([&] {
            // How much it is only matters to the window, which most never see.
            QElapsedTimer time;
            time.start();
            TransferDialog::Progress all;
            for (auto const& path : own) {
                FileTransfer::ForEach(path, [&](QFileInfo const& file) {
                    ++all.allItems;
                    all.bytes += file.isDir() || file.isSymLink() ? 0 : file.size();
                    return time.elapsed() < 1000;
                });
            }
            QMetaObject::invokeMethod(&dialog, [&dialog, all] { dialog.SetProgress(all); }, Qt::QueuedConnection);
            for (auto const& path : own) {
                FileTransfer::TakeTime();
                if (!dialog.IsCanceled())
                    throwAway(path);
            }
        });
        if (dialog.IsCanceled())
            others.clear();
    } else {
        for (auto const& path : own)
            throwAway(path);
    }
    for (auto const& path : others) {
        QString inTrash;
        if (auto const error = root.Trash(path, inTrash); error.isEmpty())
            changes.append({ UndoHistory::Change::Kind::Trashed, path, inTrash });
        else if (!error.trimmed().isEmpty())
            failed << QFileInfo(path).fileName();
    }
    UndoHistory::Instance().Record(tr("Delete"), std::move(changes));
    if (!failed.isEmpty())
        QMessageBox::warning(this, tr("Delete"), tr("These could not be moved to the Recycle Bin:\n\n%1").arg(failed.join(QLatin1Char('\n'))));
}

void MainWindow::UndoOrRedo(bool undo)
{
    auto const errors = undo ? UndoHistory::Instance().Undo() : UndoHistory::Instance().Redo();
    if (!errors.isEmpty())
        QMessageBox::warning(this, undo ? tr("Undo") : tr("Redo"), errors.mid(0, 10).join(QLatin1Char('\n')));
}

void MainWindow::DeleteForever()
{
    auto const files = Selection();
    if (files.isEmpty())
        return;
    if (m_isVista) {
        if (ConfirmDelete(this, files, true))
            FileOperation::Start(FileTransfer::Kind::Delete, files);
        return;
    }
    auto const question = files.size() == 1
        ? tr("Do you want to delete \"%1\" permanently? This can't be undone.").arg(QFileInfo(files.first()).fileName())
        : tr("Do you want to delete these %1 items permanently? This can't be undone.").arg(files.size());
    if (QMessageBox::warning(this, tr("Delete Permanently"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        FileOperation::Start(FileTransfer::Kind::Delete, files);
}

void MainWindow::ShowProperties()
{
    auto files = Selection();
    if (m_path == TrashPlace) {
        for (auto const& item : m_trashView->Selection())
            files << item.path;
        if (files.isEmpty())
            return;
    }
    if (files.isEmpty() && IsLibrary()) {
        if (LibraryProperties(*m_library, this).exec() == QDialog::Accepted) {
            UpdateLinks();
            Navigate(Here(), false);
        }
        return;
    }
    if (m_path == ComputerPlace) {
        auto const chosen = m_computer->selectionModel()->selectedIndexes();
        if (chosen.isEmpty()) {
            XdgPaths::IsSince("Vista") ? Navigate(ControlPlace + QStringLiteral("SystemInformation")) : void(Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemProperties") }));
            return;
        }
        for (auto const& index : chosen)
            files << index.data(Qt::UserRole).toString();
        files.removeIf(&UnmountedDrives::IsPlace);
        if (files.isEmpty())
            return;
    }
    if (files.isEmpty())
        files << m_path;
    for (auto const& file : files.mid(0, 5)) {
        if (!Drives::DeviceOf(file).isEmpty() || m_path == ComputerPlace)
            (new DriveProperties(file, this))->show();
        else
            (new PropertiesDialog(QFileInfo(file), this))->show();
    }
}

// What 7-Zip and Dolphin have there
void MainWindow::AddArchiveMenus(QMenu& menu)
{
    using Then = ArchiveOperation::Then;
    auto const files = Selection();
    if (files.isEmpty() || IsVirtual() || !(QFileInfo(m_path).isWritable() || RootFiles::IsNeededIn(m_path)))
        return;
    auto const shown = [this](QString const& name) { return fontMetrics().elidedText(name, Qt::ElideMiddle, 200).replace(QLatin1Char('&'), QLatin1String("&&")); };
    if (std::all_of(files.begin(), files.end(), [](auto const& file) { return ArchiveOperation::IsArchive(QFileInfo(file)); })) {
        auto const each = [files](auto const& extract) {
            for (auto const& file : files)
                extract(file);
        };
        auto* extract = menu.addMenu(tr("E&xtract"));
        extract->addAction(tr("Extract &Here"), this, [each, to = m_path] { each([&](auto const& file) { ArchiveOperation::Extract(file, to); }); });
        extract->addAction(files.size() == 1 ? tr("Extract to \"%1/\"").arg(shown(ArchiveOperation::BaseName(QFileInfo(files.first())))) : tr("Extract Each to a &Folder of Its Own"), this,
            [each, to = m_path] { each([&](auto const& file) { ArchiveOperation::Extract(file, to, ArchiveOperation::BaseName(QFileInfo(file))); }); });
        extract->addAction(tr("Extract &To..."), this, [this, each] {
            if (auto const to = QFileDialog::getExistingDirectory(this, tr("Extract To"), m_path); !to.isEmpty())
                each([&](auto const& file) { ArchiveOperation::Extract(file, to); });
        });
        extract->addSeparator();
        extract->addAction(files.size() == 1 ? tr("Extract to \"%1/\" and T&rash Archive").arg(shown(ArchiveOperation::BaseName(QFileInfo(files.first())))) : tr("Extract to Folders and T&rash Archives"), this,
            [each, to = m_path] { each([&](auto const& file) { ArchiveOperation::Extract(file, to, ArchiveOperation::BaseName(QFileInfo(file)), Then::MoveToTrash); }); });
    }
    QFileInfo const first(files.first());
    auto const base = files.size() > 1 ? QFileInfo(m_path).fileName() : first.isDir() ? first.fileName() : first.completeBaseName();
    auto* compress = menu.addMenu(tr("C&ompress"));
    for (auto const* kind : { "zip", "7z" })
        compress->addAction(tr("Add to \"%1\"").arg(shown(base + QLatin1Char('.') + QLatin1String(kind))), this, [files, kind] { ArchiveOperation::Compress(files, QLatin1String(kind)); });
    menu.addSeparator();
}

// Each folder keeps its groups, as in Windows.
static std::string KeyOf(QString const& path) { return QUrl::toPercentEncoding(path, "/").toStdString(); }

// The view, the column by which it is sorted and whether downwards, as "4,0,Ascending". The
// numbers of the views are other ones since Windows Vista. What the settings have is for
// the folders that nobody has changed yet.
void MainWindow::LoadView()
{
    QScopedValueRollback const loading(m_isLoadingView, true);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const* section = m_isVista ? "Views" : "ClassicViews";
    auto const file = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {});
    auto const text = file.Get(section, KeyOf(Here())).value_or(file.Get(section, "*").value_or("")); // the star is for all others
    auto const parts = QString::fromStdString(text).split(QLatin1Char(','));
    bool isGood = false;
    int view = parts.first().toInt(&isGood);
    if (!isGood)
        view = m_isVista ? settings.GetInt("FileManager", "VistaView").value_or(int(ViewsPopup::Details)) : settings.GetInt("FileManager", "View").value_or(HasTiles() ? s_tiles : 0);
    // As there, folders within My Pictures begin as a filmstrip.
    auto const pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!isGood && HasTiles() && pictures != QDir::homePath() && m_path.startsWith(pictures + QLatin1Char('/')) && MediaHere() == Media::Pictures)
        view = s_tiles + 2;
    SetView(std::clamp(view, 0, m_isVista ? int(ViewsPopup::Count) - 1 : HasTiles() ? s_tiles + 2 : 2), false);
    int const column = std::clamp(parts.value(1).toInt(), 0, std::max(0, m_table->header()->count() - 1));
    auto const order = parts.value(2) == QLatin1String("Descending") ? Qt::DescendingOrder : Qt::AscendingOrder;
    if (m_table->header()->sortIndicatorSection() != column || m_table->header()->sortIndicatorOrder() != order)
        m_table->sortByColumn(column, order);
}

void MainWindow::ApplyView(bool toAll)
{
    auto file = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {});
    auto const* section = m_isVista ? "Views" : "ClassicViews";
    auto const value = std::to_string(m_viewActions->actions().indexOf(m_viewActions->checkedAction())) + ',' + std::to_string(m_table->header()->sortIndicatorSection()) + (m_table->header()->sortIndicatorOrder() == Qt::DescendingOrder ? ",Descending" : ",Ascending");
    file.RemoveSection(section);
    file.RemoveSection("Groups");
    if (toAll)
        file.Set(section, "*", value);
    file.Save(FoldersFile());
    if (!toAll)
        Navigate(Here(), false);
}

void MainWindow::SaveView()
{
    if (m_isLoadingView || m_path.isEmpty() || IsVirtual())
        return;
    auto file = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {});
    auto const* header = m_table->header();
    file.Set(m_isVista ? "Views" : "ClassicViews", KeyOf(Here()), std::to_string(m_viewActions->actions().indexOf(m_viewActions->checkedAction())) + ',' + std::to_string(header->sortIndicatorSection()) + (header->sortIndicatorOrder() == Qt::DescendingOrder ? ",Descending" : ",Ascending"));
    file.Save(FoldersFile());
}

static constexpr char const* s_groupNames[] = { "None", "Name", "Modified", "Type", "Size", "Location", "Month", "Day", "Year", "Rating", "Tag", "Album", "Artist", "Genre", "Song", "AllNames" };

void MainWindow::LoadGroups()
{
    auto const text = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {}).Get("Groups", KeyOf(Here())).value_or("");
    auto by = GroupBy::None;
    for (int i = 0; i < int(std::size(s_groupNames)); ++i) {
        if (text.substr(0, text.find(',')) == s_groupNames[i])
            by = GroupBy(i);
    }
    // Each folder of a library has a heading of its own.
    if (by == GroupBy::None && m_grouped->HasFolders())
        by = GroupBy::Location;
    m_grouped->SetGroups(by, text.ends_with(",Descending"));
}

void MainWindow::SetGroups(GroupBy by, bool descends)
{
    auto file = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {});
    if (by == GroupBy::Location && !m_grouped->HasFolders())
        by = GroupBy::None;
    if (by == GroupBy::None || by == GroupBy::Location)
        file.Remove("Groups", KeyOf(Here()));
    else
        file.Set("Groups", KeyOf(Here()), std::string(s_groupNames[int(by)]) + (descends ? ",Descending" : ""));
    file.Save(FoldersFile());
    if (by != GroupBy::None && by != GroupBy::Location)
        m_table->sortByColumn(by == GroupBy::Name || by > GroupBy::Year ? FileModel::Name : by == GroupBy::Type ? FileModel::Type : by == GroupBy::Size ? FileModel::Size : FileModel::Modified, descends ? Qt::DescendingOrder : Qt::AscendingOrder);
    m_grouped->SetGroups(by, descends);
    m_views->setCurrentIndex(PageOfView());
    m_views->currentWidget()->setFocus();
}

void MainWindow::AddGroups(QMenu& menu)
{
    bool const isSeven = XdgPaths::IsSince("7");
    auto* groups = menu.addMenu(isSeven ? tr("Grou&p by") : tr("Grou&p By"));
    auto* kinds = new QActionGroup(groups);
    auto const now = m_grouped->Groups();
    for (auto const& [text, by] : { std::pair { tr("&Name"), GroupBy::Name }, { tr("Date &modified"), GroupBy::Modified }, { tr("&Type"), GroupBy::Type }, { tr("&Size"), GroupBy::Size }, { tr("(N&one)"), GroupBy::None } }) {
        if (by == GroupBy::None && now == GroupBy::None)
            continue;
        // The newest and the largest come first.
        auto* action = groups->addAction(text, this, [this, by] { SetGroups(by, by == GroupBy::Modified || by == GroupBy::Size); });
        action->setCheckable(true);
        action->setChecked(by == now);
        kinds->addAction(action);
    }
    groups->addSeparator();
    auto* directions = new QActionGroup(groups);
    for (auto const& [text, descends] : { std::pair { tr("&Ascending"), false }, { tr("&Descending"), true } }) {
        auto* action = groups->addAction(text, this, [this, now, descends] { SetGroups(now, descends); });
        action->setCheckable(true);
        action->setChecked(now != GroupBy::None && m_grouped->Descends() == descends);
        action->setEnabled(now != GroupBy::None);
        directions->addAction(action);
    }
}

// By which column the files are sorted, in the words of each version
void MainWindow::AddOrders(QMenu& menu)
{
    bool const is2000 = XdgPaths::Edition() == "2000";
    if (!m_isVista)
        menu.addSeparator();
    auto* orders = menu.addMenu(XdgPaths::IsSince("7") ? tr("S&ort by") : m_isVista ? tr("S&ort By") : is2000 ? tr("Arrange &Icons") : tr("Arrange &Icons By"));
    auto* group = new QActionGroup(orders);
    auto const* header = m_table->header();
    auto const add = [&](QString const& text, int column) {
        auto* action = orders->addAction(text, this, [this, column] { m_table->sortByColumn(column, m_table->header()->sortIndicatorOrder()); });
        action->setCheckable(true);
        action->setChecked(header->sortIndicatorSection() == column);
        group->addAction(action);
    };
    if (is2000) {
        add(tr("by &Name"), 0);
        add(tr("by &Type"), FileModel::Type);
        add(tr("by &Size"), FileModel::Size);
        add(tr("by &Date"), FileModel::Modified);
        return;
    }
    add(tr("&Name"), 0);
    if (m_isVista)
        add(tr("Date &modified"), FileModel::Modified);
    else
        add(tr("&Size"), FileModel::Size);
    add(tr("&Type"), FileModel::Type);
    if (!m_isVista) {
        add(tr("&Modified"), FileModel::Modified);
        return;
    }
    add(tr("&Size"), FileModel::Size);
    orders->addSeparator();
    auto* directions = new QActionGroup(orders);
    for (auto const& [text, order] : { std::pair { tr("&Ascending"), Qt::AscendingOrder }, { tr("&Descending"), Qt::DescendingOrder } }) {
        auto* action = orders->addAction(text, this, [this, order] { m_table->sortByColumn(m_table->header()->sortIndicatorSection(), order); });
        action->setCheckable(true);
        action->setChecked(header->sortIndicatorOrder() == order);
        directions->addAction(action);
    }
}

void MainWindow::ShowContextMenu(QAbstractItemView& view, QPoint position)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const index = view.indexAt(position);
    if (!index.isValid()) {
        m_selection->clearSelection();
        if (m_libraryBar && IsLibrary())
            AddArrangements(*menu->addMenu(tr("Arrange b&y")));
        auto* views = menu->addMenu(tr("&View"));
        views->addActions(ViewsInOrder());
        AddOrders(*menu);
        if (m_grouped)
            AddGroups(*menu);
        menu->addAction(m_refresh);
        menu->addSeparator();
        menu->addAction(m_paste);
        menu->addAction(XdgPaths::IsSince("7") ? tr("Paste &shortcut") : tr("Paste &Shortcut"), this, [this] {
            auto const* data = QApplication::clipboard()->mimeData();
            QStringList files;
            for (auto const& url : data ? data->urls() : QList<QUrl> {}) {
                if (url.isLocalFile())
                    files << url.toLocalFile();
            }
            MakeShortcuts(files, m_path, this);
        })->setEnabled(m_paste->isEnabled() && QFileInfo(m_path).isWritable());
        menu->addAction(m_terminal);
        menu->addAction(m_copyPath);
        menu->addSeparator();
        auto* added = menu->addMenu(tr("Ne&w"));
        added->addActions({ m_newFolder });
        added->addSeparator();
        added->addAction(m_newFile);
        menu->addSeparator();
        menu->addAction(m_properties);
    } else {
        auto const selected = Selection();
        bool const selectedFolder = selected.size() == 1 && QFileInfo(selected.first()).isDir();
        menu->addAction(m_run);
        menu->addAction(m_open);
        if (selected.size() == 1 && (m_run->isVisible() || Launcher::IsLauncher(QFileInfo(selected.first()))) && !RootFiles::IsWindow())
            menu->addAction(Launcher::AdministratorIcon(), Launcher::AdministratorText(), this, [this, path = selected.first()] { m_launcher.RunAsAdministrator(QFileInfo(path)); });
        if (selectedFolder)
            menu->addAction(m_openInTab);
        menu->setDefaultAction(m_run->isVisible() ? m_run : m_open);
        auto const file = m_model->fileInfo(index.siblingAtColumn(0));
        // Since Windows XP
        if (XdgPaths::IsSince("XP") && selected.size() == 1 && file.isFile() && Thumbnails::IsPicture(file)) {
            menu->addAction(XdgPaths::IsSince("7") ? tr("Set as desktop &background") : tr("Set as Desktop &Background"), this, [this, path = file.absoluteFilePath()] { SetWallpaper(path); });
            menu->addAction(tr("&Edit"), this, [path = file.absoluteFilePath()] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Paint"), path }); });
        }
        if (!file.isDir() && !Launcher::IsLauncher(file)) {
            auto const programs = m_launcher.ProgramsFor(file);
            auto* with = menu->addMenu(tr("Open &With"));
            for (auto const& program : programs) {
                auto name = QString::fromStdString(program.name).replace(QLatin1Char('&'), QLatin1String("&&"));
                with->addAction(Launcher::IconFor(&program), name, this, [this, program] { m_launcher.Launch(program, Selection()); });
            }
            with->addSeparator();
            with->addAction(tr("&Choose Program..."), this, [this, file] { m_launcher.AskAndOpen(file, this); });
        }
        menu->addSeparator();
        if (DiscImage::IsImage(file) && DiscImage::CanMount()) {
            menu->addAction(tr("&Mount"), this, [this, file] {
                if (auto const place = DiscImage::Mount(file, this); !place.isEmpty())
                    OpenFolder(place);
            });
        }
        AddArchiveMenus(*menu);
        menu->addActions({ m_cut, m_copy, m_copyPath });
        menu->addSeparator();
        menu->addAction(tr("Create &Shortcut"), this, [this, selected] { MakeShortcuts(selected, m_path, this); })->setEnabled(QFileInfo(m_path).isWritable());
        menu->addActions({ m_trash, m_rename });
        menu->addSeparator();
        menu->addAction(m_properties);
    }
    menu->popup(view.viewport()->mapToGlobal(position));
}

// The highlight goes there while the menu is open, but the folder that is shown
// stays.
void MainWindow::ShowTreeMenu(QPoint position)
{
    auto const index = m_tree->indexAt(position);
    if (!index.isValid())
        return;
    auto const path = m_folders->PathOf(index);
    auto const highlight = [this](QModelIndex const& where) {
        {
            QSignalBlocker const blocker(m_tree->selectionModel());
            m_tree->selectionModel()->setCurrentIndex(where, QItemSelectionModel::ClearAndSelect);
        }
        m_tree->viewport()->update();
    };
    highlight(index);
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(menu, &QMenu::aboutToHide, this, [this, highlight] { highlight(m_folders->IndexOf(m_path)); });
    menu->setDefaultAction(menu->addAction(tr("E&xplore"), this, [this, path] { Navigate(path); }));
    menu->addAction(tr("&Open"), this, [path] { (new MainWindow(path))->show(); });
    menu->addAction(tr("Open in New &Tab"), this, [this, path] { OpenTab(path); });
    bool const isFolder = QFileInfo(path).isDir();
    if (isFolder)
        menu->addAction(tr("S&earch..."), this, [path] { (new SearchWindow(path))->show(); });
    if (path == TrashPlace) {
        menu->addSeparator();
        menu->addAction(tr("Empty Recycle &Bin"), this, [this] { TrashView::Empty(this); })->setEnabled(TrashCan::Count() > 0);
    }
    if (isFolder) {
        menu->addSeparator();
        if (!m_folders->IsFixed(index))
            menu->addAction(tr("Cu&t"), this, [this, path] { CopyToClipboard(true, { path }); });
        menu->addAction(tr("&Copy"), this, [this, path] { CopyToClipboard(false, { path }); });
        auto const* data = QApplication::clipboard()->mimeData();
        menu->addAction(tr("&Paste"), this, [this, path] { PasteInto(path); })->setEnabled(data && data->hasUrls());
        if (!m_folders->IsFixed(index)) {
            menu->addSeparator();
            menu->addAction(tr("&Delete"), this, [this, path] { Trash({ path }); });
            // Once the menu has given the focus back
            menu->addAction(tr("Rena&me"), this, [this, path] { QTimer::singleShot(0, this, [this, path] { m_tree->edit(m_folders->IndexOf(path)); }); });
        }
        menu->addSeparator();
        menu->addAction(tr("P&roperties"), this, [this, path] { (new PropertiesDialog(QFileInfo(path), this))->show(); });
    }
    menu->popup(m_tree->viewport()->mapToGlobal(position));
}

void MainWindow::UpdateActions()
{
    m_back->setEnabled(m_position > 0);
    m_forward->setEnabled(m_position + 1 < m_history.size());
    m_up->setEnabled(m_path != ComputerPlace);
    auto const selected = Selection();
    // Asks for the password when it comes to that
    bool const writable = !IsVirtual() && (QFileInfo(m_path).isWritable() || RootFiles::IsNeededIn(m_path));
    for (auto* action : { m_open, m_copy, m_copyTo })
        action->setEnabled(!selected.isEmpty());
    m_run->setVisible(selected.size() == 1 && ProgramTypeOf(QFileInfo(selected.first())) != ProgramType::None);
    for (auto* action : { m_terminal, m_properties, m_copyPath })
        action->setEnabled(!IsVirtual());
    for (auto* action : { m_cut, m_trash, m_delete, m_moveTo })
        action->setEnabled(!selected.isEmpty() && writable);
    m_rename->setEnabled(selected.size() == 1 && writable);
    m_newFolder->setEnabled(writable);
    m_newFile->setEnabled(writable);
    auto const* data = QApplication::clipboard()->mimeData();
    m_paste->setEnabled(writable && data && data->hasUrls());
    if (m_path != TrashPlace)
        return;
    bool const chosen = !m_trashView->selectedItems().isEmpty();
    for (auto* action : { m_restore, m_trash, m_properties })
        action->setEnabled(chosen);
    m_emptyTrash->setEnabled(!m_trashView->Items().isEmpty());
}

void MainWindow::UpdateStatus()
{
    UpdateInfo();
    if (IsSearching() && !m_isVista) {
        auto const selected = m_results->Selection().size();
        m_status->setText(selected ? tr("%1 object(s) selected").arg(selected) : m_results->IsRunning() ? tr("Searching...") : tr("%1 object(s)").arg(m_results->topLevelItemCount()));
        m_sizes->clear();
        return;
    }
    if (m_path == TrashPlace) {
        auto const selected = m_trashView->Selection();
        qint64 bytes = m_trashView->SizeOfAll();
        if (!selected.isEmpty()) {
            bytes = 0;
            for (auto const& item : selected)
                bytes += QFileInfo(item.path).isDir() ? 0 : QFileInfo(item.path).size();
        }
        m_status->setText(selected.isEmpty() ? tr("%1 object(s)").arg(m_trashView->Items().size()) : tr("%1 object(s) selected").arg(selected.size()));
        m_sizes->setText(bytes < 1024 ? tr("%1 bytes").arg(bytes) : HumanSize(bytes));
        return;
    }
    if (IsVirtual()) {
        auto const* view = m_category == ConnectionsPage ? m_connections : m_path == ControlPlace ? m_control : m_computer;
        auto const selection = view->selectionModel()->selectedIndexes();
        m_status->setText(tr("%1 object(s)").arg(view->model()->rowCount()));
        if (!selection.isEmpty() && m_path == ControlPlace) {
            m_status->setText(selection.first().data(Qt::ToolTipRole).toString());
        } else if (!selection.isEmpty()) {
            for (auto const& volume : Volumes()) {
                if (volume.path == selection.first().data(Qt::UserRole).toString())
                    m_status->setText(tr("Free Space: %1, Capacity: %2").arg(InfoPanel::ThreeDigits(volume.free), InfoPanel::ThreeDigits(volume.total)));
            }
        }
        m_sizes->clear();
        return;
    }
    auto const selected = Selection();
    qint64 bytes = 0;
    int count = 0;
    if (selected.isEmpty()) {
        for (auto const& folder : IsLibrary() ? m_library->Existing() : QStringList { m_path }) {
            auto const root = m_model->index(folder);
            int const rows = m_model->rowCount(root);
            count += rows;
            for (int row = 0; row < rows; ++row)
                bytes += m_model->SizeOf(m_model->index(row, 0, root));
        }
    } else {
        count = int(selected.size());
        for (auto const& path : selected) {
            bytes += m_model->SizeOf(m_model->index(path));
        }
    }
    m_sizes->setText(bytes < 1024 ? tr("%1 bytes").arg(bytes) : HumanSize(bytes));
    m_status->setText(!selected.isEmpty() ? tr("%1 object(s) selected").arg(count)
                                          : tr("%1 object(s) (Disk free space: %2)").arg(count).arg(QLocale().formattedDataSize(QStorageInfo(m_path).bytesAvailable(), 2, QLocale::DataSizeTraditionalFormat)));
}

void MainWindow::SetWallpaper(QString const& path)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("Desktop", "Wallpaper", path.toStdString());
    settings.Remove("Desktop", "Slides"); // or the next one takes its place
    if (!settings.Save(XdgPaths::SettingsFile()))
        QMessageBox::warning(this, windowTitle(), tr("The wallpaper could not be set."));
}

MainWindow::Media MainWindow::MediaHere() const
{
    if (IsVirtual())
        return Media::None;
    if (m_mediaOf == m_path)
        return m_media;
    m_mediaOf = m_path;
    int pictures = 0, music = 0, videos = 0, all = 0;
    // Some are enough to know, and quick in the largest folder.
    for (QDirIterator files(m_path, QDir::Files); files.hasNext() && all < 200;) {
        files.next();
        ++all;
        auto const ending = files.fileInfo().suffix().toLower();
        static QStringList const s_music { QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("wav"), QStringLiteral("wma"), QStringLiteral("m4a"), QStringLiteral("aac"), QStringLiteral("mid"), QStringLiteral("midi") };
        static QStringList const s_videos { QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"), QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("m4v") };
        if (Thumbnails::IsPicture(files.fileInfo()))
            ++pictures;
        else if (s_music.contains(ending))
            ++music;
        else if (s_videos.contains(ending))
            ++videos;
    }
    auto const places = [this](QStandardPaths::StandardLocation place) {
        auto const path = QStandardPaths::writableLocation(place);
        return path != QDir::homePath() && m_path == path;
    };
    m_media = pictures * 2 > all || places(QStandardPaths::PicturesLocation) ? Media::Pictures : music * 2 > all || places(QStandardPaths::MusicLocation) ? Media::Music : videos * 2 > all || places(QStandardPaths::MoviesLocation) ? Media::Videos : Media::None;
    return m_media;
}

void MainWindow::SetBackground()
{
    if (!m_tiles)
        return;
    m_mediaOf.clear();
    auto const media = MediaHere();
    // Only folders with pictures have the filmstrip.
    auto* film = m_viewActions->actions().at(s_tiles + 2);
    film->setVisible(media == Media::Pictures || film->isChecked());
    m_tiles->SetBackground(media == Media::Pictures ? ShellStyle::Get(ShellStyle::PicturesLarge) : media == Media::Music ? ShellStyle::Get(ShellStyle::MusicLarge) : media == Media::Videos ? ShellStyle::Get(ShellStyle::VideoLarge) : QPixmap());
}

// The words of Windows XP
void MainWindow::UpdateTasks()
{
    if (!TaskPane::IsAvailable())
        return;
    using Task = TaskPane::Task;
    using Group = TaskPane::Group;
    auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    auto const run = [](char const* program, char const* argument = nullptr) {
        return [program, argument] {
            QStringList command { QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program) };
            if (argument)
                command << QLatin1String(argument);
            Launcher::Run(command);
        };
    };
    auto const place = [this](QString const& path) { return Task { IconOfPlace(path), NameOfPlace(path), [this, path] { Navigate(path); } }; };
    auto const documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QList<Group> groups;
    Group places { tr("Other Places") };
    Group details { tr("Details") };
    auto const selected = m_path == TrashPlace ? QStringList {} : Selection();
    if (m_path == ComputerPlace) {
        groups << Group { tr("System Tasks"), { { icon("task-information"), tr("View system information"), run("SystemProperties") }, { icon("add-remove-programs"), tr("Add or remove programs"), run("PackageManager") }, { icon("control-panel"), tr("Change a setting"), [this] { Navigate(ControlPlace); } } } };
        places.tasks << place(documents) << place(ControlPlace) << place(TrashPlace);
    } else if (m_path == ControlPlace) {
        bool const isClassic = HasClassicControlPanel();
        if (m_category.isEmpty() || !m_categoryPage) {
            Group panel { tr("Control Panel") };
            panel.isSpecial = true;
            panel.icon = icon("control-panel");
            panel.tasks << Task { icon("control-panel"), isClassic ? tr("Switch to Category View") : tr("Switch to Classic View"), [this, isClassic] {
                Remember("ClassicControlPanel", !isClassic);
                m_category.clear();
                Sound::Play("Navigating");
                ShowControlPanel();
                UpdateStatus();
                m_tasks->Unfold();
            } };
            groups << panel;
            Group also { tr("See Also"), { { icon("system-software-install"), tr("Package Manager"), run("PackageManager") }, { icon("preferences-desktop-default-applications"), tr("Default Programs"), run("Applets", "defaults") } } };
            groups << also;
        } else if (m_category == ConnectionsPage) {
            Group tasks { tr("Network Tasks") };
            tasks.tasks << Task { icon("connection-new"), tr("Create a new connection"), [this] { Connection::OpenSettings(this, { QStringLiteral("--create") }); } };
            auto const* chosen = ChosenConnection();
            if (chosen) {
                auto const connection = *chosen;
                auto const again = [this] { m_connectionWatcher->Refresh(); };
                if (Connection::HasManager())
                    tasks.tasks << Task { icon("network-connections"), connection.isDisabled ? tr("Enable this network device") : tr("Disable this network device"), [this, connection, again] { connection.SetEnabled(connection.isDisabled, this, again); } };
                if (Connection::HasManager() && !connection.isDisabled)
                    tasks.tasks << Task { icon("connection-repair"), tr("Repair this connection"), [this, connection, again] { connection.Repair(this, again); } };
                if (!connection.isDisabled)
                    tasks.tasks << Task { icon("network-idle"), tr("View status of this connection"), [this] { Q_EMIT m_connections->activated(m_connections->currentIndex()); } };
                tasks.tasks << Task { icon("document-properties"), tr("Change settings of this connection"), [this] { Connection::OpenSettings(this); } };
            }
            groups << tasks;
            places.tasks << place(ControlPlace) << place(documents) << place(ComputerPlace);
            details.details = chosen ? QStringList { chosen->title, chosen->kind == Connection::Kind::Wireless ? tr("Wireless") : tr("LAN or High-Speed Internet"), chosen->State(), chosen->device } : QStringList { tr("Network Connections"), tr("System Folder") };
        } else if (!m_shownCategory.seeAlso.isEmpty()) {
            groups << Group { tr("See Also"), m_shownCategory.seeAlso };
        }
    } else if (m_path == TrashPlace) {
        Group tasks { tr("Recycle Bin Tasks") };
        auto const chosen = m_trashView->Selection();
        if (!m_trashView->Items().isEmpty())
            tasks.tasks << Task { icon("user-trash"), tr("Empty the Recycle Bin"), [this] { m_emptyTrash->trigger(); } };
        if (!chosen.isEmpty())
            tasks.tasks << Task { icon("edit-undo"), chosen.size() == 1 ? tr("Restore this item") : tr("Restore the selected items"), [this] { m_restore->trigger(); } };
        else if (!m_trashView->Items().isEmpty())
            tasks.tasks << Task { icon("edit-undo"), tr("Restore all items"), [this] { m_trashView->Restore(m_trashView->Items()); } };
        if (!tasks.tasks.isEmpty())
            groups << tasks;
        places.tasks << Task { icon("user-desktop"), tr("Desktop"), [this] { Navigate(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)); } } << place(documents) << place(ComputerPlace);
    } else {
        if (auto const media = MediaHere(); media != Media::None && ThemeWatcher::Instance().Current().GetSkin()) {
            Group special;
            special.isSpecial = true;
            auto const open = [this](char const* program, QStringList const& options) {
                return [this, program, options] {
                    auto files = Selection();
                    if (files.isEmpty()) {
                        for (auto const& file : QDir(m_path).entryInfoList(QDir::Files, QDir::Name))
                            files << file.filePath();
                    }
                    files.removeIf([](QString const& path) { return QFileInfo(path).isDir(); });
                    if (!files.isEmpty())
                        Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program) } + options + files.mid(0, 500));
                };
            };
            if (media == Media::Pictures) {
                special.title = tr("Picture Tasks");
                special.icon = ShellStyle::Get(ShellStyle::PicturesIcon);
                special.background = ShellStyle::Get(ShellStyle::Pictures);
                special.tasks << Task { icon("task-slide-show"), tr("View as a slide show"), open("ImageViewer", { QStringLiteral("--slide-show") }) };
                if (selected.size() == 1 && Thumbnails::IsPicture(QFileInfo(selected.first())))
                    special.tasks << Task { icon("user-desktop"), tr("Set as desktop background"), [this, path = selected.first()] { SetWallpaper(path); } };
            } else if (media == Media::Music) {
                special.title = tr("Music Tasks");
                special.icon = ShellStyle::Get(ShellStyle::MusicIcon);
                special.background = ShellStyle::Get(ShellStyle::Music);
                special.tasks << Task { icon("task-music"), selected.isEmpty() ? tr("Play all") : tr("Play selection"), open("MediaPlayer", {}) };
            } else {
                special.title = tr("Video Tasks");
                special.icon = ShellStyle::Get(ShellStyle::VideoIcon);
                special.background = ShellStyle::Get(ShellStyle::Video);
                special.tasks << Task { icon("task-music"), selected.isEmpty() ? tr("Play all") : tr("Play selection"), open("MediaPlayer", {}) };
            }
            groups << special;
        }
        Group tasks { tr("File and Folder Tasks") };
        auto const add = [&](char const* name, QString const& text, QAction* action) {
            if (action->isEnabled())
                tasks.tasks << Task { icon(name), text, [action] { action->trigger(); } };
        };
        bool const isFolder = selected.size() == 1 && QFileInfo(selected.first()).isDir();
        if (selected.isEmpty()) {
            add("folder-new", tr("Make a new folder"), m_newFolder);
            add("edit-paste", tr("Paste the copied items"), m_paste);
            tasks.tasks << Task { icon("system-search"), tr("Search this folder"), [this] { m_searchHere->trigger(); } };
        } else if (selected.size() == 1) {
            add("task-rename", isFolder ? tr("Rename this folder") : tr("Rename this file"), m_rename);
            add("task-move", isFolder ? tr("Move this folder") : tr("Move this file"), m_moveTo);
            add("task-copy", isFolder ? tr("Copy this folder") : tr("Copy this file"), m_copyTo);
            add("edit-delete", isFolder ? tr("Delete this folder") : tr("Delete this file"), m_trash);
        } else {
            add("task-move", tr("Move the selected items"), m_moveTo);
            add("task-copy", tr("Copy the selected items"), m_copyTo);
            add("edit-delete", tr("Delete the selected items"), m_trash);
        }
        groups << tasks;
        if (auto const parent = ParentOf(m_path); parent != m_path && parent != ComputerPlace)
            places.tasks << place(parent);
        for (auto const& path : QStringList { documents, ComputerPlace, TrashPlace }) {
            if (path != m_path && (places.tasks.isEmpty() || places.tasks.first().text != NameOfPlace(path)))
                places.tasks << place(path);
        }
    }
    if (!places.tasks.isEmpty())
        groups << places;
    auto const date = [](QFileInfo const& file) { return tr("Date Modified: %1").arg(QLocale().toString(file.lastModified().date(), QLocale::LongFormat) + QStringLiteral(", ") + QLocale().toString(file.lastModified().time(), QLocale::ShortFormat)); };
    if (selected.size() == 1) {
        QFileInfo const file(selected.first());
        details.details << file.fileName() << m_model->index(selected.first()).siblingAtColumn(FileModel::Type).data().toString() << date(file);
        if (!file.isDir())
            details.details << tr("Size: %1").arg(InfoPanel::ThreeDigits(file.size()));
    } else if (selected.size() > 1) {
        qint64 bytes = 0;
        for (auto const& path : selected)
            bytes += QFileInfo(path).isDir() ? 0 : QFileInfo(path).size();
        details.details << tr("%1 items selected.").arg(selected.size()) << tr("Total File Size: %1").arg(InfoPanel::ThreeDigits(bytes));
    } else if (details.details.isEmpty()) {
        details.details << NameOfPlace(m_path) << (IsVirtual() ? tr("System Folder") : tr("File Folder"));
        auto const marked = m_path == ComputerPlace ? m_computer->selectionModel()->selectedIndexes() : QModelIndexList {};
        for (auto const& volume : Volumes()) {
            if (marked.size() == 1 && volume.path == marked.first().data(Qt::UserRole).toString())
                details.details = { marked.first().data().toString(), volume.type, tr("Free Space: %1").arg(InfoPanel::ThreeDigits(volume.free)), tr("Total Size: %1").arg(InfoPanel::ThreeDigits(volume.total)) };
        }
        if (marked.size() > 1)
            details.details = { tr("%1 items selected.").arg(marked.size()) };
        if (!IsVirtual())
            details.details << date(QFileInfo(m_path));
    }
    if (m_path != ControlPlace || m_category == ConnectionsPage)
        groups << details;
    m_tasks->SetGroups(groups);
}

void MainWindow::UpdateInfo()
{
    if (m_isVista) {
        UpdateCommands();
        UpdateDetails();
        return;
    }
    UpdateTasks();
    if (m_tiles)
        m_tiles->ShowChosen();
    m_info->SetPlace(IconOfPlace(m_path), NameOfPlace(m_path));
    if (m_path == TrashPlace) {
        DescribeTrash();
        return;
    }
    m_info->SetHint(tr("Select an item to view its description."));
    if (IsVirtual()) {
        auto const selection = (m_path == ControlPlace ? m_control : m_computer)->selectionModel()->selectedIndexes();
        if (selection.isEmpty())
            return;
        if (selection.size() > 1) {
            m_info->SetItem({}, { tr("%1 items selected.").arg(selection.size()) });
            return;
        }
        auto const name = selection.first().data().toString();
        m_info->SetItem(name, { selection.first().data(Qt::ToolTipRole).toString() });
        for (auto const& volume : Volumes()) {
            if (m_path == ComputerPlace && volume.path == selection.first().data(Qt::UserRole).toString())
                m_info->SetDisk(name, volume.type, volume.total, volume.free);
        }
        return;
    }
    auto const selected = Selection();
    if (selected.size() > 1)
        m_info->SetItem({}, { tr("%1 items selected.").arg(selected.size()) });
    if (selected.size() != 1)
        return;
    auto const index = m_model->index(selected.first());
    QFileInfo const file(selected.first());
    QStringList details { index.siblingAtColumn(2).data().toString(), {}, tr("Modified: %1").arg(QLocale().toString(file.lastModified(), QLocale::ShortFormat)) };
    if (!file.isDir())
        details << QString() << tr("Size: %1").arg(InfoPanel::ThreeDigits(m_model->SizeOf(index)));
    m_info->SetItem(file.fileName(), details);
}

// The same words as in Windows 2000
void MainWindow::DescribeTrash()
{
    using Part = InfoPanel::Part;
    using Kind = Part::Kind;
    auto const text = [](QString const& words) { return Part { Kind::Text, words }; };
    auto const selected = m_trashView->Selection();
    auto const restore = [this] { m_restore->trigger(); };
    if (selected.size() == 1) {
        auto const& item = selected.first();
        QList<Part> parts { text(TrashView::TypeOf(item)) };
        if (!item.original.isEmpty()) {
            auto const directory = QFileInfo(item.original).path();
            parts << text({}) << text(tr("Original Location:")) << Part { Kind::Link, directory, [this, directory] { OpenFolder(directory); } };
        }
        parts << text({}) << text(tr("Date Deleted:")) << text(QLocale().toString(item.deleted, QLocale::ShortFormat))
              << text({}) << text(tr("To move this item back to its original location, click:")) << Part { Kind::Button, tr("Restore"), restore };
        m_info->SetParts(QFileInfo(item.original.isEmpty() ? item.path : item.original).fileName(), parts);
        return;
    }
    if (!selected.isEmpty()) {
        m_info->SetParts({}, { text(tr("%1 items selected.").arg(selected.size())), text({}), text(tr("To move these items back to their original locations, click:")), Part { Kind::Button, tr("Restore"), restore } });
        return;
    }
    QList<Part> parts { text(tr("This folder contains files and folders that you have deleted from your computer.")), text({}) };
    if (m_trashView->Items().isEmpty())
        parts << text(tr("There are no items in the Recycle Bin."));
    else
        parts << text(tr("To permanently remove all items and reclaim disk space, click:")) << Part { Kind::Button, tr("Empty Recycle Bin"), [this] { m_emptyTrash->trigger(); } }
              << text({}) << text(tr("To move all items back to their original locations, click:")) << Part { Kind::Button, tr("Restore All"), [this] { m_trashView->Restore(m_trashView->Items()); } }
              << text({}) << text(tr("Select an item to view its description."));
    m_info->SetParts({}, parts);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QMainWindow::closeEvent(event);
    if (!event->isAccepted() || !m_plainSize.isValid())
        return;
    auto folders = ConfigFile::Load(FoldersFile()).value_or(ConfigFile {});
    auto const section = SizeSection();
    folders.Set(section, "Width", std::to_string(m_plainSize.width()));
    folders.Set(section, "Height", std::to_string(m_plainSize.height()));
    folders.Set(section, "Maximized", isMaximized() ? "true" : "false");
    folders.Save(FoldersFile());
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    // Qt tells of the new size before it tells that the window is maximized.
    QTimer::singleShot(0, this, [this] {
        if (!isVisible() || isMaximized() || isFullScreen() || m_isRestoring)
            return;
        // At the edge of the screen, by Snap, it only fills one half for now.
        auto const whole = screen()->availableSize();
        if (int const rest = whole.width() / 2 - width(); rest >= 0 && rest <= 20 && height() > whole.height() - 100)
            return;
        m_plainSize = size();
    });
    FitInfo();
}

void MainWindow::WindowStateChanged(Qt::WindowStates before)
{
    // Nobody else knows the size of a window that was maximized from the start.
    if (!(before & Qt::WindowMaximized) || isMaximized() || isFullScreen() || isMinimized() || !m_plainSize.isValid())
        return;
    m_isRestoring = true;
    QTimer::singleShot(0, this, [this] {
        resize(m_plainSize);
        QTimer::singleShot(0, this, [this] { m_isRestoring = false; });
    });
}

void MainWindow::ShowCompanion(bool show)
{
    if (show && !m_companion) {
        m_companion = new SearchCompanion;
        findChild<QSplitter*>(QStringLiteral("panes"))->insertWidget(0, m_companion);
        MakeResults();
        if (m_views->indexOf(m_results) < 0)
            m_views->addWidget(m_results);
        m_results->setFrameStyle(QFrame::NoFrame);
        connect(m_companion, &SearchCompanion::Closed, this, [this] { ShowCompanion(false); });
        connect(m_companion, &SearchCompanion::StopWanted, this, [this] {
            m_results->Stop();
            m_companion->SetProgress(m_results->topLevelItemCount(), false);
            UpdateStatus();
        });
        connect(m_companion, &SearchCompanion::Wanted, this, [this](SearchCriteria const& criteria) {
            m_isSearching = true;
            m_views->setCurrentWidget(m_results);
            m_results->Start(criteria);
            setWindowTitle(tr("Search Results"));
            UpdateActions();
            UpdateStatus();
        });
        connect(m_results, &SearchResults::LookingIn, m_companion, &SearchCompanion::SetLookingIn);
        connect(m_results, &SearchResults::Changed, m_companion, [this] { m_companion->SetProgress(m_results->topLevelItemCount(), m_results->IsRunning()); });
    }
    if (!m_companion)
        return;
    m_showCompanion->setChecked(show);
    if (show && m_showFolders->isChecked())
        m_showFolders->trigger();
    if (show)
        m_companion->Begin(m_path == TrashPlace || m_path == ControlPlace ? ComputerPlace : m_path);
    m_companion->setVisible(show);
    if (!show && m_isSearching && m_results->IsRunning())
        m_results->Stop();
    FitInfo();
}

// The panel needs room, which the files need more.
void MainWindow::FitInfo()
{
    if (m_isVista)
        return;
    // In Windows XP, the folders take the place of the tasks.
    bool const hasTasks = TaskPane::IsAvailable();
    bool const fits = m_options.webView && width() - (m_pane->isHidden() ? 0 : m_pane->width()) >= 420;
    m_info->setVisible(fits && !hasTasks);
    m_tasks->setVisible(fits && hasTasks && m_pane->isHidden() && !(m_companion && !m_companion->isHidden()));
}

}
