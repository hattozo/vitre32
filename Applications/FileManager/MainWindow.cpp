// SPDX-License-Identifier: BSD-2-Clause
#include "MainWindow.h"

#include "FileOperation.h"
#include "FileTable.h"
#include "PathBar.h"
#include "PropertiesDialog.h"
#include "TrashWindow.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32Shell/HumanSize.h>
#include <LibVitre32Shell/IconView.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColumnView>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QMouseEvent>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

namespace Vitre32 {

static constexpr auto s_filter = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs | QDir::System;
static constexpr auto s_directoryFilter = QDir::AllDirs | QDir::NoDotAndDotDot;
// What other file managers use to tell cutting from copying.
static QString const s_kdeCut = QStringLiteral("application/x-kde-cutselection");
static QString const s_gnomeFiles = QStringLiteral("x-special/gnome-copied-files");

static void Remember(char const* key, int value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("FileManager", key, std::to_string(value));
    settings.Save(XdgPaths::SettingsFile());
}
static void Remember(char const* key, bool value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("FileManager", key, value ? "true" : "false");
    settings.Save(XdgPaths::SettingsFile());
}

// The side buttons of a mouse, wherever in the window the pointer is.
bool MainWindow::eventFilter(QObject* object, QEvent* event)
{
    // Pressing one twice quickly counts as two.
    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick)
        return QMainWindow::eventFilter(object, event);
    auto const button = static_cast<QMouseEvent*>(event)->button();
    auto const* widget = qobject_cast<QWidget*>(object);
    if ((button != Qt::BackButton && button != Qt::ForwardButton) || !widget || widget->window() != this)
        return QMainWindow::eventFilter(object, event);
    (button == Qt::BackButton ? m_back : m_forward)->trigger(); // nothing if there is nowhere to go
    return true;
}

MainWindow::MainWindow(QString const& path)
    : m_model(new FileModel(this))
    , m_directories(new FileModel(this))
    , m_selection(new QItemSelectionModel(m_model, this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    m_model->setFilter(s_filter);
    m_directories->setFilter(s_directoryFilter);
    m_directories->setRootPath(QStringLiteral("/"));
    CreateViews();
    CreateActions();
    qApp->installEventFilter(this);
    resize(640, 480);

    for (auto* model : { m_model, m_directories }) {
        connect(model, &FileModel::Dropped, this, [](QStringList const& files, QString const& directory, bool move) {
            FileOperation::Start(move ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, directory);
        });
    }
    // Several changes in a row need only one update.
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(0);
    connect(timer, &QTimer::timeout, this, [this] {
        // The directory may have been deleted.
        if (!QFileInfo(m_path).isDir()) {
            Navigate(ParentOf(m_path));
            return;
        }
        if (!m_toSelect.isEmpty())
            SelectWhenListed(m_toSelect);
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

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("FileManager", "ShowDotfiles").value_or(false))
        m_showHidden->trigger();
    SetView(std::clamp(settings.GetInt("FileManager", "View").value_or(0), 0, 2), false);
    Navigate(path);
}

void MainWindow::CreateViews()
{
    m_tree = new QTreeView;
    m_tree->setModel(m_directories);
    m_tree->setHeaderHidden(true);
    for (int column = 1; column < m_directories->columnCount(); ++column)
        m_tree->hideColumn(column);
    // The root directory is an item, too.
    m_tree->setRootIndex(QModelIndex());
    m_tree->setIndentation(16);
    m_tree->setIconSize({ 16, 16 });
    m_tree->setUniformRowHeights(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setExpandsOnDoubleClick(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(false);
    m_tree->setDragDropMode(QAbstractItemView::DropOnly);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setStretchLastSection(false);
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](QModelIndex const& index) {
        if (auto const path = m_directories->filePath(index); index.isValid() && path != m_path)
            Navigate(path);
    });

    m_icons = new IconView(false);
    m_icons->setMovement(QListView::Snap);
    m_icons->setUniformItemSizes(true);
    SetUpView(*m_icons);

    m_table = new FileTable;
    SetUpView(*m_table);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(0, Qt::AscendingOrder);

    m_columns = new QColumnView;
    m_columns->setIconSize({ 16, 16 });
    SetUpView(*m_columns);

    m_views = new QStackedWidget;
    for (auto* view : { static_cast<QWidget*>(m_icons), static_cast<QWidget*>(m_table), static_cast<QWidget*>(m_columns) })
        m_views->addWidget(view);

    auto* splitter = new QSplitter;
    splitter->addWidget(m_tree);
    splitter->addWidget(m_views);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 175, 460 });
    splitter->setChildrenCollapsible(false);
    setCentralWidget(splitter);

    m_status = new QLabel;
    statusBar()->addWidget(m_status, 1);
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
    connect(&view, &QAbstractItemView::activated, this, &MainWindow::Open);
    connect(&view, &QWidget::customContextMenuRequested, this, [this, &view](QPoint position) { ShowContextMenu(view, position); });
}

void MainWindow::CreateActions()
{
    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, auto&& callback) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        addAction(action);
        return action;
    };
    m_back = make(tr("&Back"), "go-previous", QKeySequence(Qt::ALT | Qt::Key_Left), [this] { GoInHistory(-1); });
    m_forward = make(tr("&Forward"), "go-next", QKeySequence(Qt::ALT | Qt::Key_Right), [this] { GoInHistory(1); });
    m_up = make(tr("&Up"), "go-up", QKeySequence(Qt::ALT | Qt::Key_Up), [this] {
        auto const from = m_path;
        Navigate(ParentOf(m_path));
        SelectWhenListed(from);
    });
    m_home = make(tr("&Home Directory"), "user-home", QKeySequence(Qt::ALT | Qt::Key_Home), [this] { Navigate(QDir::homePath()); });
    m_terminal = make(tr("Open &Terminal Here"), "utilities-terminal", QKeySequence(Qt::Key_F4), [this] { m_launcher.OpenTerminal(m_path); });
    m_newFolder = make(tr("New &Directory"), "folder-new", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { Create(tr("New Directory"), true); });
    m_newFile = make(tr("New &File"), "document-new", QKeySequence(Qt::CTRL | Qt::Key_N), [this] { Create(tr("New File.txt"), false); });
    m_open = make(tr("&Open"), "document-open", QKeySequence(Qt::CTRL | Qt::Key_O), [this] {
        for (auto const& index : m_selection->selectedRows())
            Open(index);
    });
    m_rename = make(tr("&Rename"), "edit-rename", QKeySequence(Qt::Key_F2), [this] { Rename(); });
    m_trash = make(tr("Move to T&rash"), "edit-delete", QKeySequence(Qt::Key_Delete), [this] { Trash(); });
    m_delete = make(tr("&Delete Permanently..."), "", QKeySequence(Qt::SHIFT | Qt::Key_Delete), [this] { DeleteForever(); });
    m_cut = make(tr("Cu&t"), "edit-cut", QKeySequence::Cut, [this] { CopyToClipboard(true); });
    m_copy = make(tr("&Copy"), "edit-copy", QKeySequence::Copy, [this] { CopyToClipboard(false); });
    m_copyPath = make(tr("Copy as P&ath"), "edit-copy", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), [this] {
        // Of the directory itself if nothing is selected.
        auto const paths = Selection();
        QApplication::clipboard()->setText(paths.isEmpty() ? m_path : paths.join(QLatin1Char('\n')));
    });
    m_paste = make(tr("&Paste"), "edit-paste", QKeySequence::Paste, [this] { Paste(); });
    m_selectAll = make(tr("Select &All"), "edit-select-all", QKeySequence::SelectAll, [this] { CurrentView()->selectAll(); });
    m_properties = make(tr("P&roperties"), "document-properties", QKeySequence(Qt::ALT | Qt::Key_Return), [this] { ShowProperties(); });
    m_showHidden = make(tr("&Show Dotfiles"), "", QKeySequence(Qt::CTRL | Qt::Key_H), [this](bool show) {
        auto const hidden = show ? QDir::Filters(QDir::Hidden) : QDir::Filters();
        m_model->setFilter(s_filter | hidden);
        m_directories->setFilter(s_directoryFilter | hidden);
        Remember("ShowDotfiles", show);
    });
    m_showHidden->setCheckable(true);

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    // What is shown around the files
    auto* layout = new QMenu(tr("&Layout"), this);
    auto const addToLayout = [&](QString const& text, char const* key, bool byDefault, QKeySequence const& shortcut, std::function<void(bool)> apply) {
        auto* action = make(text, "", shortcut, [this, key, apply](bool show) {
            apply(show);
            Remember(key, show);
        });
        bool const shown = settings.GetBool("FileManager", key).value_or(byDefault);
        action->setCheckable(true);
        action->setChecked(shown);
        layout->addAction(action);
        // Once everything exists
        QTimer::singleShot(0, this, [apply, shown] { apply(shown); });
    };
    addToLayout(tr("&Toolbar"), "ShowToolbar", true, {}, [this](bool show) { m_tools->setVisible(show); });
    addToLayout(tr("&Location Bar"), "ShowLocationBar", true, {}, [this](bool show) { m_location->setVisible(show); });
    addToLayout(tr("&Status Bar"), "ShowStatusBar", true, {}, [this](bool show) { statusBar()->setVisible(show); });
    addToLayout(tr("&Folder Pane"), "ShowFolderPane", true, QKeySequence(Qt::CTRL | Qt::Key_P), [this](bool show) { m_tree->setVisible(show); });
    layout->addSeparator();
    addToLayout(tr("Full &Address"), "FullAddress", false, {}, [this](bool show) { m_pathBar->SetAlwaysText(show); });

    m_viewActions = new QActionGroup(this);
    int number = 0;
    for (auto const& [text, icon] : { std::pair { tr("View as &Icons"), "view-list-icons" }, std::pair { tr("View as &Table"), "view-list-details" },
             std::pair { tr("View as &Columns"), "view-list-columns" } }) {
        auto* action = make(text, icon, QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + number)), [this, number] { SetView(number); });
        action->setCheckable(true);
        action->setChecked(number == 0);
        m_viewActions->addAction(action);
        ++number;
    }

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addActions({ m_newFile, m_newFolder });
    file->addSeparator();
    file->addActions({ m_open, m_terminal, m_properties });
    file->addSeparator();
    file->addAction(make(tr("New &Window"), "window-new", QKeySequence(Qt::CTRL | Qt::Key_T), [this] { (new MainWindow(m_path))->show(); }));
    file->addAction(make(tr("&Quit"), "", QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); }));
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addActions({ m_cut, m_copy, m_copyPath, m_paste });
    edit->addSeparator();
    edit->addAction(m_selectAll);
    edit->addSeparator();
    edit->addActions({ m_rename, m_trash, m_delete });
    auto* view = menuBar()->addMenu(tr("&View"));
    view->addMenu(layout);
    view->addSeparator();
    view->addActions(m_viewActions->actions());
    view->addSeparator();
    view->addAction(m_showHidden);
    auto* go = menuBar()->addMenu(tr("&Go"));
    go->addActions({ m_back, m_forward, m_up, m_home });
    auto* trashCan = make(tr("&Trash"), "user-trash", QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_T), [] { (new TrashWindow)->show(); });
    go->addAction(trashCan);
    go->addSeparator();
    go->addAction(make(tr("&Location..."), "", QKeySequence(Qt::CTRL | Qt::Key_L), [this] { m_pathBar->Edit(); }));
    auto* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&About File Manager"), this, [this] {
        QMessageBox::about(this, tr("About File Manager"), tr("File Manager\nPart of Vitre32 %1, in the style of SerenityOS.").arg(QStringLiteral(VITRE32_VERSION)));
    });

    auto* tools = m_tools = addToolBar(tr("Tools"));
    tools->setObjectName(QStringLiteral("tools"));
    tools->setMovable(false);
    tools->setIconSize({ 16, 16 });
    for (auto const& group : { QList<QAction*> { m_back, m_forward, m_up, m_home, trashCan }, { m_terminal }, { m_newFolder, m_newFile }, { m_trash, m_rename },
             { m_cut, m_copy, m_paste }, m_viewActions->actions() }) {
        if (!tools->actions().isEmpty())
            tools->addSeparator();
        tools->addActions(group);
    }
    setContextMenuPolicy(Qt::NoContextMenu); // which could hide the toolbars
    addToolBarBreak();
    auto* location = m_location = addToolBar(tr("Location"));
    location->setMovable(false);
    m_pathBar = new PathBar;
    m_pathBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    location->addWidget(m_pathBar);
    connect(m_pathBar, &PathBar::Chosen, this, [this](QString const& path) {
        if (!QFileInfo::exists(path))
            QMessageBox::warning(this, tr("Location"), tr("\"%1\" does not exist.").arg(path));
        else
            Navigate(path);
    });
}

QAbstractItemView* MainWindow::CurrentView() const { return qobject_cast<QAbstractItemView*>(m_views->currentWidget()); }

void MainWindow::SetView(int number, bool settingsChanged)
{
    m_views->setCurrentIndex(number);
    m_viewActions->actions().at(number)->setChecked(true);
    if (settingsChanged)
        Remember("View", number);
    CurrentView()->setFocus();
}

// Location

QString MainWindow::ParentOf(QString const& path) const
{
    auto parent = QFileInfo(path).absolutePath();
    while (!QFileInfo(parent).isDir())
        parent = QFileInfo(parent).absolutePath();
    return parent;
}

void MainWindow::Navigate(QString const& wanted, bool remember)
{
    auto path = QDir::cleanPath(QFileInfo(wanted.isEmpty() ? QDir::homePath() : wanted).absoluteFilePath());
    QString file;
    if (!QFileInfo(path).isDir()) {
        file = path;
        path = ParentOf(path);
    }
    if (QFileInfo const info(path); !info.isReadable() || !info.isExecutable()) {
        QMessageBox::warning(this, tr("File Manager"), tr("You are not allowed to open \"%1\".").arg(path));
        if (!m_path.isEmpty()) {
            LocationChanged(); // selects the old one in the tree again
            return;
        }
        path = QDir::homePath();
    }
    m_path = path;
    m_toSelect.clear();
    if (remember) {
        m_history = m_history.mid(0, m_position + 1);
        if (m_history.isEmpty() || m_history.last() != path)
            m_history << path;
        m_position = int(m_history.size()) - 1;
    }
    auto const root = m_model->setRootPath(path);
    m_selection->clear();
    m_fitColumns = true;
    m_icons->setRootIndex(root);
    m_table->setRootIndex(root);
    m_columns->setRootIndex(root);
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

void MainWindow::LocationChanged()
{
    setWindowTitle(tr("%1 - File Manager").arg(m_path));
    m_pathBar->SetPath(m_path);
    auto const index = m_directories->index(m_path);
    {
        QSignalBlocker const blocker(m_tree->selectionModel());
        m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    }
    for (auto parent = index; parent.isValid(); parent = parent.parent())
        m_tree->expand(parent);
    // Once the directories above it have been read.
    QTimer::singleShot(150, this, [this, path = m_path] {
        if (path == m_path)
            m_tree->scrollTo(m_directories->index(path));
    });
    m_tree->viewport()->update();
    UpdateActions();
    UpdateStatus();
}

void MainWindow::SelectWhenListed(QString const& path)
{
    auto const index = m_model->index(path);
    if (!index.isValid() || index.parent() != m_icons->rootIndex()) {
        m_toSelect = path;
        return;
    }
    m_toSelect.clear();
    m_selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    CurrentView()->scrollTo(index);
    if (std::exchange(m_editSelected, false))
        Rename();
}

// Files

QStringList MainWindow::Selection() const
{
    QStringList paths;
    for (auto const& index : m_selection->selectedIndexes()) {
        if (index.column() == 0)
            paths << m_model->filePath(index);
    }
    return paths;
}

void MainWindow::Open(QModelIndex const& index)
{
    auto const file = m_model->fileInfo(index);
    if (file.isDir())
        Navigate(file.absoluteFilePath());
    else
        m_launcher.OpenFile(file);
}

void MainWindow::Create(QString const& name, bool directory)
{
    QDir const dir(m_path);
    auto const unique = UniqueName(m_path, name);
    QFile file(dir.filePath(unique));
    if (!(directory ? dir.mkdir(unique) : file.open(QIODevice::WriteOnly | QIODevice::NewOnly))) {
        QMessageBox::warning(this, tr("File Manager"), tr("\"%1\" could not be created.").arg(unique));
        return;
    }
    // Let the user name it right away.
    m_editSelected = true;
    SelectWhenListed(dir.filePath(unique));
}

void MainWindow::Rename()
{
    if (auto const index = m_selection->currentIndex(); index.isValid())
        CurrentView()->edit(index.siblingAtColumn(0));
}

void MainWindow::CopyToClipboard(bool cut)
{
    QList<QUrl> urls;
    QByteArray gnome = cut ? "cut" : "copy";
    for (auto const& path : Selection()) {
        urls << QUrl::fromLocalFile(path);
        gnome += '\n' + urls.last().toEncoded();
    }
    if (urls.isEmpty())
        return;
    auto* data = new QMimeData;
    data->setUrls(urls);
    data->setText(Selection().join(QLatin1Char('\n')));
    data->setData(s_kdeCut, cut ? "1" : "0");
    data->setData(s_gnomeFiles, gnome);
    QApplication::clipboard()->setMimeData(data);
}

void MainWindow::Paste()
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
    bool const cut = data->data(s_kdeCut) == "1" || data->data(s_gnomeFiles).startsWith("cut\n");
    FileOperation::Start(cut ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, m_path);
    if (cut)
        QApplication::clipboard()->clear(); // they will be gone from there
}

void MainWindow::Trash()
{
    QStringList failed;
    for (auto const& path : Selection()) {
        if (!QFile::moveToTrash(path))
            failed << QFileInfo(path).fileName();
    }
    if (!failed.isEmpty())
        QMessageBox::warning(this, tr("Move to Trash"), tr("These could not be moved to the trash:\n\n%1").arg(failed.join(QLatin1Char('\n'))));
}

void MainWindow::DeleteForever()
{
    auto const files = Selection();
    if (files.isEmpty())
        return;
    auto const question = files.size() == 1
        ? tr("Do you want to delete \"%1\" permanently? This can't be undone.").arg(QFileInfo(files.first()).fileName())
        : tr("Do you want to delete these %1 items permanently? This can't be undone.").arg(files.size());
    if (QMessageBox::warning(this, tr("Delete Permanently"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        FileOperation::Start(FileTransfer::Kind::Delete, files);
}

void MainWindow::ShowProperties()
{
    auto files = Selection();
    if (files.isEmpty())
        files << m_path;
    for (auto const& file : files.mid(0, 5))
        (new PropertiesDialog(QFileInfo(file), this))->show();
}

void MainWindow::ShowContextMenu(QAbstractItemView& view, QPoint position)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const index = view.indexAt(position);
    if (!index.isValid()) {
        m_selection->clearSelection();
        menu->addActions({ m_newFolder, m_newFile });
        menu->addSeparator();
        menu->addActions({ m_paste, m_terminal });
        menu->addAction(m_copyPath);
        menu->addSeparator();
        menu->addAction(m_showHidden);
        menu->addSeparator();
        menu->addAction(m_properties);
    } else {
        menu->addAction(m_open);
        menu->setDefaultAction(m_open);
        auto const file = m_model->fileInfo(index.siblingAtColumn(0));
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
        menu->addActions({ m_cut, m_copy, m_copyPath });
        menu->addSeparator();
        menu->addActions({ m_rename, m_trash });
        menu->addSeparator();
        menu->addAction(m_properties);
    }
    menu->popup(view.viewport()->mapToGlobal(position));
}

void MainWindow::UpdateActions()
{
    m_back->setEnabled(m_position > 0);
    m_forward->setEnabled(m_position + 1 < m_history.size());
    m_up->setEnabled(m_path != QLatin1String("/"));
    auto const selected = Selection();
    bool const writable = QFileInfo(m_path).isWritable();
    for (auto* action : { m_open, m_copy })
        action->setEnabled(!selected.isEmpty());
    for (auto* action : { m_cut, m_trash, m_delete })
        action->setEnabled(!selected.isEmpty() && writable);
    m_rename->setEnabled(selected.size() == 1 && writable);
    m_newFolder->setEnabled(writable);
    m_newFile->setEnabled(writable);
    auto const* data = QApplication::clipboard()->mimeData();
    m_paste->setEnabled(writable && data && data->hasUrls());
}

void MainWindow::UpdateStatus()
{
    auto const root = m_model->index(m_path);
    auto const selected = Selection();
    qint64 bytes = 0;
    int count = 0;
    if (selected.isEmpty()) {
        count = m_model->rowCount(root);
        for (int row = 0; row < count; ++row) {
            bytes += m_model->SizeOf(m_model->index(row, 0, root));
        }
    } else {
        count = int(selected.size());
        for (auto const& path : selected) {
            bytes += m_model->SizeOf(m_model->index(path));
        }
    }
    auto const size = HumanSize(bytes);
    if (!selected.isEmpty())
        m_status->setText(tr("%1 selected (%2)").arg(count).arg(size));
    else
        m_status->setText(count == 1 ? tr("1 item (%1)").arg(size) : tr("%1 items (%2)").arg(count).arg(size));
}

}
