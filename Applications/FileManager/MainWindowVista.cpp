// SPDX-License-Identifier: BSD-2-Clause
// Explorer of Windows Vista: glass with the address at the top, a bar with what
// can be done here, links and folders at the left, and what is selected below.
#include "MainWindow.h"

#include "ControlPages.h"
#include "DiscImage.h"
#include "FileTable.h"
#include "FolderTree.h"
#include "InfoPanel.h"
#include "SearchResults.h"
#include "SearchWindow.h"
#include "TileView.h"
#include "TrashView.h"
#include "LibraryPages.h"
#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/ProgramFile.h>
#include <LibVitreWayland/ShellClient.h>

#include <QHeaderView>
#include <QActionGroup>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QImageReader>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QStatusBar>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

// Again with each visual style
static void Paint(QWidget& widget, QColor const& color)
{
    widget.setPalette({});
    auto colors = widget.palette();
    colors.setColor(QPalette::Window, color);
    colors.setColor(QPalette::Base, color);
    if (!IsClassicExplorer())
        colors.setColor(QPalette::HighlightedText, Qt::black); // on the light blue
    widget.setPalette(colors);
    widget.setAutoFillBackground(true);
}

void MainWindow::CreateVistaBars()
{
    m_menuBar = menuBar();
    auto* header = new QWidget;
    auto* column = new QVBoxLayout(header);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_navigation = new NavigationBar(m_back, m_forward, [this](QMenu& menu) {
        // The places before and after this one, which has a mark
        for (int i = std::min(int(m_history.size()) - 1, m_position + 8); i >= std::max(0, m_position - 8); --i) {
            auto const& place = m_history.at(i);
            auto const name = place.startsWith(ControlPlace) && place != ControlPlace ? ControlPages::NameOf(place.mid(ControlPlace.size())) : NameOfPlace(place);
            auto* action = menu.addAction(name, this, [this, step = i - m_position] { GoInHistory(step); });
            action->setCheckable(true);
            action->setChecked(i == m_position);
        }
    });
    m_commands = new CommandBar;
    connect(m_menuBar, &QMenuBar::triggered, this, &MainWindow::HideMenu);
    // Or the window would throw it away.
    m_menuBar->setParent(header);
    m_menuBar->hide();
    column->addWidget(m_navigation);
    column->addWidget(m_menuBar);
    column->addWidget(CreateTabBand(*m_tabBar));
    column->addWidget(m_commands);
    setMenuWidget(header);
    setContextMenuPolicy(Qt::NoContextMenu);

    connect(&m_navigation->Address(), &BreadcrumbBar::Chosen, this, [this](QString const& path) {
        if (!path.startsWith(ControlPlace) && path != ComputerPlace && path != TrashPlace && !QFileInfo::exists(path)) {
            QMessageBox::critical(this, tr("Explorer"), tr("Cannot find \"%1\". Make sure the path is correct.").arg(path));
            return;
        }
        Navigate(path);
    });
    connect(&m_navigation->Address(), &BreadcrumbBar::RefreshWanted, m_refresh, &QAction::trigger);
    connect(&m_navigation->Address(), &BreadcrumbBar::StopWanted, this, [this] {
        if (m_isSearching)
            m_results->Stop();
        m_navigation->Address().Finish(true);
        UpdateStatus();
    });
    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](QString const& path) {
        if (path == m_path && !m_isSearching)
            m_navigation->Address().Finish();
    });
    auto* wait = new QTimer(this); // until the user has typed more
    wait->setSingleShot(true);
    wait->setInterval(250);
    auto const search = [this] { Search(m_navigation->Search().Text()); };
    connect(wait, &QTimer::timeout, this, search);
    connect(&m_navigation->Search(), &SearchField::Changed, wait, qOverload<>(&QTimer::start));
    connect(&m_navigation->Search(), &SearchField::Entered, this, search);
    m_navigation->Search().SetHint(tr("Type to search the current view"));
    m_commands->SetHelp([this] { CreateAboutDialog(this)->open(); });
    PaintVista();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &MainWindow::PaintVista);
}

void MainWindow::CreateVistaPane()
{
    m_pane = new QWidget;
    auto* column = new QVBoxLayout(m_pane);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_links = new LinksPane;
    m_foldersTitle = new FoldersTitle;
    // There, the tree always follows after the libraries.
    bool const isSeven = XdgPaths::IsSince("7");
    m_foldersTitle->setVisible(!isSeven);
    connect(m_links, &LinksPane::Chosen, this, [this](QString const& path) { Navigate(path); });
    connect(m_links, &LinksPane::Dropped, this, [this](QStringList const& files, QString const& place, bool move) {
        auto const library = place.startsWith(ControlPlace) ? Library::FindPage(place.mid(ControlPlace.size())) : std::nullopt;
        if (auto const folder = library ? library->SaveFolder() : place; folder.startsWith(QLatin1Char('/')))
            Q_EMIT m_folders->Dropped(files, folder, move);
    });
    m_tree->setFrameStyle(QFrame::NoFrame);
    if (isSeven) {
        // All of it scrolls.
        auto* area = new QScrollArea;
        area->setFrameStyle(QFrame::NoFrame);
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setWidgetResizable(true);
        area->setWidget(m_links);
        column->addWidget(area, 1);
    } else {
        column->addWidget(m_links);
    }
    column->addWidget(m_foldersTitle);
    column->addWidget(m_tree, 1);
    // Without the tree, the title is at the bottom.
    auto const show = [this, column](bool isOpen) {
        m_tree->setVisible(isOpen);
        m_foldersTitle->SetOpen(isOpen);
        if (!XdgPaths::IsSince("7"))
            column->setStretchFactor(m_links, isOpen ? 0 : 1);
    };
    m_allFolders = new QAction(tr("&All Folders"), this);
    m_allFolders->setCheckable(true);
    connect(m_allFolders, &QAction::triggered, m_foldersTitle, &FoldersTitle::Clicked);
    show(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ShowTree").value_or(!isSeven));
    m_allFolders->setChecked(!m_tree->isHidden());
    connect(m_foldersTitle, &FoldersTitle::Clicked, this, [this, show] {
        bool const isOpen = m_tree->isHidden();
        m_allFolders->setChecked(isOpen);
        show(isOpen);
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("FileManager", "ShowTree", isOpen ? "true" : "false");
        settings.Save(XdgPaths::SettingsFile());
    });
}

namespace {

// One line, as wide as needed to take hold of it
class ThinSplitter final : public QSplitter {
public:
    ThinSplitter() { setHandleWidth(4); }

private:
    class Handle final : public QSplitterHandle {
    public:
        using QSplitterHandle::QSplitterHandle;

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            if (IsClassicExplorer()) {
                painter.fillRect(rect(), ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]));
                return;
            }
            painter.fillRect(rect(), VistaViewColor());
            bool const isSeven = XdgPaths::IsSince("7");
            painter.fillRect(0, 0, 1, height(), isSeven ? QColor(214, 229, 245) : QColor(167, 186, 197));
            if (!isSeven)
                painter.fillRect(1, 0, 1, height(), Qt::white);
        }
    };
    QSplitterHandle* createHandle() override { return new Handle(orientation(), this); }
};

}

void MainWindow::LayOutLikeVista()
{
    m_pages = new ControlPages(m_launcher);
    connect(m_pages, &ControlPages::Chosen, this, [this](QString const& page) {
        if (page.isEmpty() && HasClassicControl())
            SetClassicControl(false);
        // The libraries say that way that one has changed.
        if (page == QLatin1String("Libraries!")) {
            UpdateLinks();
            UpdateDetails();
            return;
        }
        Navigate(page.startsWith(QLatin1Char('/')) ? page : ControlPlace + page);
    });
    connect(m_pages, &ControlPages::ClassicViewWanted, this, [this] {
        SetClassicControl(true);
        Navigate(ControlPlace);
    });
    connect(m_pages, &ControlPages::FolderOptionsWanted, this, [this] { ShowFolderOptions(this); });
    m_views->addWidget(m_pages);

    // The classic view has the same at its left.
    m_classicControl = new QWidget;
    auto* row = new QHBoxLayout(m_classicControl);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto* pane = new ControlPages(m_launcher);
    pane->ShowOnlyPane();
    connect(pane, &ControlPages::Chosen, this, [this] {
        SetClassicControl(false);
        Navigate(ControlPlace);
    });
    row->addWidget(pane);
    row->addWidget(m_control, 1);
    m_control->show(); // it was a hidden page before
    m_views->addWidget(m_classicControl);

    m_results = new SearchResults;
    connect(m_results, &SearchResults::Wanted, this, [this](QString const& path) { Open(QFileInfo(path)); });
    connect(m_results, &SearchResults::Changed, this, [this] {
        if (!m_results->IsRunning())
            m_navigation->Address().Finish();
        UpdateActions();
        UpdateStatus();
    });
    connect(m_results, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        if (!m_results->itemAt(at))
            return;
        auto const path = m_results->itemAt(at)->data(0, Qt::UserRole).toString();
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions({ m_run, m_open });
        menu->setDefaultAction(m_run->isVisible() ? m_run : m_open);
        menu->addAction(tr("Open File &Location"), this, [this, path] {
            Navigate(QFileInfo(path).path());
            SelectWhenListed(path);
        });
        menu->addSeparator();
        menu->addActions({ m_cut, m_copy, m_copyPath });
        menu->addSeparator();
        menu->addAction(m_trash);
        menu->addSeparator();
        menu->addAction(m_properties);
        menu->popup(m_results->viewport()->mapToGlobal(at));
    });
    m_views->addWidget(m_results);

    m_grouped = new GroupedFiles;
    SetUpView(*m_grouped);
    m_views->addWidget(m_grouped);
    auto& columns = m_grouped->Header();
    connect(m_table->header(), &QHeaderView::sortIndicatorChanged, m_grouped, &GroupedFiles::ShowSorted);
    m_grouped->ShowSorted(m_table->header()->sortIndicatorSection(), m_table->header()->sortIndicatorOrder());
    connect(&columns, &QHeaderView::sortIndicatorChanged, m_table, &QTreeView::sortByColumn);
    connect(&columns, &QHeaderView::sortIndicatorChanged, m_grouped, &GroupedFiles::ShowSorted);
    auto const size = [this, &columns] {
        for (int i = 0; i < columns.count(); ++i)
            columns.resizeSection(i, m_table->header()->sectionSize(i));
        for (int place = 0; place < columns.count(); ++place)
            columns.moveSection(columns.visualIndex(m_table->header()->logicalIndex(place)), place);
    };
    connect(m_table->header(), &QHeaderView::sectionResized, this, size);
    connect(m_table->header(), &QHeaderView::sectionMoved, this, size);

    for (auto* view : m_views->findChildren<QAbstractItemView*>()) {
        view->setFrameStyle(QFrame::NoFrame);
        view->setProperty("vitreExplorer", true); // see VitreStyle
    }
    // There, lists begin further to the right.
    if (XdgPaths::IsSince("7")) {
        connect(m_views, &QStackedWidget::currentChanged, this, [this] { m_views->setContentsMargins(m_views->currentWidget() == m_table && !IsClassicExplorer() ? 12 : 0, 0, 0, 0); });
        m_views->setContentsMargins(m_views->currentWidget() == m_table ? 12 : 0, 0, 0, 0);
        Paint(*m_views, VistaViewColor());
    }
    auto* splitter = new ThinSplitter;
    splitter->addWidget(m_pane);
    if (XdgPaths::IsSince("7")) {
        auto* files = new QWidget;
        auto* rows = new QVBoxLayout(files);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        m_libraryBar = new LibraryBar;
        m_libraryBar->hide();
        connect(m_libraryBar, &LibraryBar::LocationsWanted, this, [this] {
            if (m_library && LibraryLocations(*m_library, this).exec() == QDialog::Accepted) {
                UpdateLinks();
                Navigate(ControlPlace + m_library->Page(), false);
            }
        });
        m_libraryBar->arrange = [this](QMenu& menu) {
            auto* kinds = new QActionGroup(&menu);
            for (auto const& [text, by] : { std::pair { tr("Folder"), GroupBy::None }, { QString(), GroupBy::None }, { tr("Date modified"), GroupBy::Modified }, { tr("Type"), GroupBy::Type }, { tr("Name"), GroupBy::Name } }) {
                if (text.isEmpty()) {
                    menu.addSeparator();
                    continue;
                }
                auto* action = menu.addAction(text, this, [this, by] {
                    SetGroups(by, by == GroupBy::Modified);
                    ShowLibraryBar();
                });
                action->setCheckable(true);
                action->setChecked(m_grouped->Groups() == by);
                kinds->addAction(action);
            }
        };
        rows->addWidget(m_libraryBar);
        rows->addWidget(m_views, 1);
        splitter->addWidget(files);
    } else {
        splitter->addWidget(m_views);
    }
    m_preview = new PreviewPane;
    m_preview->hide();
    splitter->addWidget(m_preview);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 158, 626, 200 });
    splitter->setChildrenCollapsible(false);
    m_details = new DetailsPane;
    auto* central = new QWidget;
    auto* column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(splitter, 1);
    column->addWidget(m_details);
    setCentralWidget(central);

    m_status = new QLabel;
    m_sizes = new QLabel;
    m_zone = new QLabel;
    statusBar()->addWidget(m_status, 1);
    statusBar()->addWidget(m_sizes);
    statusBar()->setAutoFillBackground(true);
}

void MainWindow::PaintVista()
{
    auto const color = VistaViewColor();
    Paint(*m_menuBar, IsClassicExplorer() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]) : QColor(240, 240, 240));
    for (auto* widget : { m_pane, static_cast<QWidget*>(m_tree), centralWidget() })
        Paint(*widget, color);
    for (auto* view : m_views->findChildren<QAbstractItemView*>())
        Paint(*view, color);
}

bool MainWindow::HasClassicControl() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ClassicControlPanel").value_or(false); }

void MainWindow::SetClassicControl(bool isClassic)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("FileManager", "ClassicControlPanel", isClassic ? "true" : "false");
    settings.Save(XdgPaths::SettingsFile());
}

// The Control Panel has none of all that.
void MainWindow::FitVista()
{
    if (!m_navigation || !m_details)
        return;
    // The libraries and Games are places of Explorer, but Games has no tree.
    bool const isControl = m_path == ControlPlace && !ControlPages::IsElsewhere(m_category);
    m_commands->setVisible(!isControl);
    m_pane->setVisible(!isControl && m_showsPane && m_category != QLatin1String("Games"));
    if (XdgPaths::IsSince("7"))
        UpdateLinks(); // which one is here
    m_details->setVisible(!isControl && m_showDetails->isChecked());
    m_preview->setVisible(!isControl && m_showPreview->isChecked());
}

void MainWindow::UpdateLinks()
{
    QList<LinksPane::Link> links;
    auto const add = [&](QString const& path) {
        bool const isPlace = !path.startsWith(QLatin1Char('/'));
        if (!path.isEmpty() && (isPlace || QFileInfo(path).isDir()) && std::none_of(links.begin(), links.end(), [&](auto const& link) { return link.path == path; }))
            links << LinksPane::Link { IconOfPlace(path), NameOfPlace(path), path, false, path == m_path };
    };
    if (XdgPaths::IsSince("7")) {
        auto const heading = [&](char const* icon, char const* fallback, QString const& name, QString const& path = {}) {
            if (!links.isEmpty())
                links << LinksPane::Link {};
            links << LinksPane::Link { QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(fallback))), name, path, true, !path.isEmpty() && path == Here() };
        };
        heading("vitre32-favorites", "bookmarks", tr("Favorites"));
        add(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
        add(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        add(QDir::homePath());
        auto const own = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        for (int i = 1; i < 9; ++i)
            add(QString::fromStdString(own.Get("Favorites", "Place" + std::to_string(i)).value_or("")));
        heading("vitre32-libraries", "folder-documents", tr("Libraries"), LibrariesPlace);
        for (auto const& library : Library::All()) {
            if (auto const path = ControlPlace + library.Page(); library.isShown)
                links << LinksPane::Link { library.Icon(), library.name, path, false, path == Here() || (m_library && m_library->key == library.key) };
        }
        heading("computer", "my-computer", tr("Computer"), ComputerPlace);
        for (auto const& volume : Volumes())
            links << LinksPane::Link { volume.icon, volume.name, volume.path, false, volume.path == m_path };
        heading("network-workgroup", "network-server", tr("Network"), ControlPlace + QStringLiteral("NetworkCenter"));
        m_links->SetLinks(links);
        return;
    }
    for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::DownloadLocation })
        add(QStandardPaths::writableLocation(place));
    // Those of the menu Favorites
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i)
        add(QString::fromStdString(*place));
    m_links->SetLinks(links.mid(0, 12));
}

void MainWindow::ShowLibraryBar()
{
    if (!m_libraryBar)
        return;
    m_libraryBar->setVisible(m_library.has_value());
    if (!m_library)
        return;
    auto const by = m_grouped->Groups();
    m_libraryBar->Set(*m_library, IsLibrary() ? QString() : NameOfPlace(m_path), by == GroupBy::Modified ? tr("Date modified") : by == GroupBy::Type ? tr("Type") : by == GroupBy::Name ? tr("Name") : by == GroupBy::Size ? tr("Size") : tr("Folder"));
}

// "Include in library"
void MainWindow::AddToLibraryMenu(QMenu& menu, QString const& folder)
{
    for (auto const& library : Library::All()) {
        auto* action = menu.addAction(library.Icon(), QString(library.name).replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, folder, included = library]() {
            auto library = included;
            library.folders << folder;
            if (library.save.isEmpty())
                library.save = folder;
            Library::Save(library);
            UpdateLinks();
        });
        action->setEnabled(!library.folders.contains(folder));
    }
    menu.addSeparator();
    menu.addAction(tr("Create new library"), this, [this, folder] {
        Library::Save(Library::MakeNew({ folder }, NameOfPlace(folder)));
        UpdateLinks();
    });
}

void MainWindow::Search(QString const& text)
{
    if (m_path == ControlPlace && m_category != QLatin1String("Libraries")) {
        if (m_views->currentWidget() != m_pages && !text.trimmed().isEmpty())
            m_views->setCurrentWidget(m_pages);
        m_pages->SetFilter(text);
        if (text.trimmed().isEmpty() && HasClassicControl() && m_category.isEmpty())
            ShowControlPanel();
        return;
    }
    if (text.trimmed().isEmpty()) {
        if (m_isSearching)
            Navigate(Here(), false);
        return;
    }
    m_isSearching = true;
    m_views->setCurrentWidget(m_results);
    QStringList folders { IsVirtual() ? QDir::homePath() : m_path };
    if (IsLibrary())
        folders = m_library->Existing();
    else if (m_category == QLatin1String("Libraries")) {
        folders.clear();
        for (auto const& library : Library::All())
            folders << library.Existing();
        folders.removeDuplicates();
    }
    m_results->Start(folders, text.trimmed());
    if (m_navigation) {
        m_navigation->Address().ShowSearch(NameOfPlace(IsVirtual() && m_category != QLatin1String("Libraries") ? QDir::homePath() : IsLibrary() || IsVirtual() ? Here() : m_path));
        m_navigation->Address().Begin();
    }
    UpdateActions();
    UpdateStatus();
}

void MainWindow::EndSearch()
{
    if (!m_isSearching)
        return;
    m_isSearching = false;
    m_results->Stop();
    m_results->clear();
    if (m_navigation)
        m_navigation->Address().Finish(true);
}

void MainWindow::UpdateCommands()
{
    if (!m_commands)
        return;
    using Command = CommandBar::Command;
    auto const icon = [](char const* name, char const* fallback = "") { return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback))); };
    auto const run = [](char const* program, QStringList arguments = {}) {
        return [program, arguments] { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program) } + arguments); };
    };
    auto const trigger = [](QAction* action) { return [action] { action->trigger(); }; };
    QList<Command> commands;
    commands << Command { icon("vitre32-organize", "folder-open"), tr("Organize"), {}, [this](QMenu& menu) {
        menu.addActions({ m_newFolder, m_newFile });
        m_newFolder->setText(tr("New &Folder"));
        menu.addSeparator();
        menu.addActions({ m_cut, m_copy, m_paste, m_undo, m_redo });
        menu.addSeparator();
        menu.addAction(m_selectAll);
        menu.addSeparator();
        auto* layout = menu.addMenu(QIcon::fromTheme(QStringLiteral("vitre32-layout")), tr("&Layout"));
        layout->addActions({ m_showMenu, m_showDetails, m_showPreview, m_showNavigation });
        if (XdgPaths::IsSince("7"))
            layout->addAction(m_allFolders);
        menu.addAction(tr("F&older and Search Options"), this, [this] { ShowFolderOptions(this); });
        menu.addSeparator();
        menu.addActions({ m_trash, m_rename, m_properties });
        menu.addSeparator();
        menu.addAction(tr("&Close"), this, &QWidget::close);
        connect(&menu, &QObject::destroyed, m_newFolder, [action = m_newFolder] { action->setText(tr("&Folder")); });
    } };
    bool const isSeven = XdgPaths::IsSince("7");
    if (isSeven && !IsClassicExplorer())
        commands.first().icon = {};
    m_commands->SetPreview(isSeven && m_path != ControlPlace ? std::function<void()>([this] { m_showPreview->trigger(); }) : nullptr);
    if (m_path == ControlPlace) {
        if (m_category == QLatin1String("Games"))
            commands << Command { {}, tr("Tools"), {}, [this, run](QMenu& menu) {
                menu.addAction(tr("&Hardware"), this, run("DeviceManager"));
                menu.addAction(tr("&Display Devices"), this, [this] { Navigate(ControlPlace + QStringLiteral("ScreenResolution")); });
                menu.addAction(tr("&Input Devices"), this, run("MouseSettings"));
                menu.addAction(tr("&Audio Devices"), this, run("SoundSettings"));
                menu.addSeparator();
                menu.addAction(tr("&Programs and Features"), this, run("PackageManager"));
            } };
        else if (m_category == QLatin1String("Libraries"))
            commands << Command { {}, tr("New library"), [this] { m_pages->AddLibrary(); } };
        m_commands->SetPopup(-1, {});
        m_commands->SetCommands(commands);
        return;
    }
    int const number = int(m_viewActions->actions().indexOf(m_viewActions->checkedAction()));
    commands << Command { XdgPaths::IsSince("7") ? icon(number == ViewsPopup::Details ? "view-list-details" : number == ViewsPopup::List || number == ViewsPopup::Small ? "view-list-compact" : "view-list-icons") : ViewsPopup::IconOf(ViewsPopup::View(std::max(0, number)), true), tr("Views"), [this, number] {
        // One after another, as in the original
        static constexpr int order[] { ViewsPopup::List, ViewsPopup::Details, ViewsPopup::Tiles, ViewsPopup::Large };
        auto const found = std::find(std::begin(order), std::end(order), number);
        SetView(found == std::end(order) || found + 1 == std::end(order) ? order[0] : *(found + 1));
    }, [](QMenu&) {} };
    m_commands->SetPopup(1, [this, number](QPoint at) {
        auto* popup = new ViewsPopup(ViewsPopup::View(std::max(0, number)), this);
        connect(popup, &ViewsPopup::Chosen, this, [this](int view) { SetView(view); });
        popup->move(at);
        popup->show();
        return popup;
    });

    if (m_path == ComputerPlace && !m_isSearching) {
        auto const chosen = m_computer->selectionModel()->selectedIndexes();
        if (!chosen.isEmpty()) {
            auto const path = chosen.first().data(Qt::UserRole).toString();
            if (DiscImage::CanUnmount(path)) {
                commands << Command { icon("media-eject"), tr("Eject"), [this, path] {
                    if (DiscImage::Unmount(path, this) && m_path == ComputerPlace)
                        ShowComputer();
                } };
            }
        }
        commands << Command { icon("vitre32-system", "my-computer"), tr("System properties"), [this] { Navigate(ControlPlace + QStringLiteral("SystemInformation")); } }
                 << Command { icon("vitre32-uninstall", "add-remove-programs"), tr("Uninstall or change a program"), run("PackageManager") }
                 << Command { icon("control-panel"), tr("Open Control Panel"), [this] { Navigate(ControlPlace); } };
    } else if (m_path == TrashPlace && !m_isSearching) {
        auto const selected = m_trashView->Selection();
        if (!m_trashView->Items().isEmpty())
            commands << Command { icon("user-trash"), tr("Empty the Recycle Bin"), trigger(m_emptyTrash) };
        if (!selected.isEmpty())
            commands << Command { icon("edit-undo"), selected.size() == 1 ? tr("Restore this item") : tr("Restore the selected items"), trigger(m_restore) };
        else if (!m_trashView->Items().isEmpty())
            commands << Command { icon("edit-undo"), tr("Restore all items"), [this] { m_trashView->Restore(m_trashView->Items()); } };
    } else if (auto const selected = Selection(); !selected.isEmpty()) {
        QFileInfo const file(selected.first());
        if (selected.size() == 1 && file.isDir()) {
            commands << Command { icon("folder-open"), tr("Open"), trigger(m_open) };
        } else if (selected.size() == 1 && ProgramTypeOf(file) != ProgramType::None) {
            commands << Command { icon("system-run"), tr("Run"), trigger(m_run) };
        } else if (!file.isDir()) {
            commands << Command { Launcher::IconForFile(file), Thumbnails::IsPicture(file) ? tr("Preview") : tr("Open"), trigger(m_open), [this, file](QMenu& menu) {
                for (auto const& program : m_launcher.ProgramsFor(file)) {
                    auto name = QString::fromStdString(program.name).replace(QLatin1Char('&'), QLatin1String("&&"));
                    menu.addAction(Launcher::IconFor(&program), name, this, [this, program] { m_launcher.Launch(program, Selection()); });
                }
                menu.addSeparator();
                menu.addAction(tr("&Choose Default Program..."), this, [this, file] { m_launcher.AskAndOpen(file, this); });
            } };
        }
        if (m_isSearching && selected.size() == 1) {
            commands << Command { icon("folder-open"), tr("Open file location"), [this, path = selected.first()] {
                Navigate(QFileInfo(path).path());
                SelectWhenListed(path);
            } };
        }
        if (!QStandardPaths::findExecutable(QStringLiteral("xdg-email")).isEmpty() && std::none_of(selected.begin(), selected.end(), [](auto const& path) { return QFileInfo(path).isDir(); })) {
            commands << Command { icon("vitre32-mail", "internet-mail"), tr("E-mail"), [selected] {
                QStringList command { QStringLiteral("xdg-email") };
                for (auto const& path : selected)
                    command << QStringLiteral("--attach") << path;
                Launcher::Run(command);
            } };
        }
    }
    if (!IsVirtual() && !m_isSearching && m_hasPictures) {
        commands << Command { icon("vitre32-slide-show", "image-x-generic"), tr("Slide Show"), [this] {
            auto const selected = Selection();
            QDir const directory(m_path);
            auto first = selected.isEmpty() || !Thumbnails::IsPicture(QFileInfo(selected.first())) ? QString() : selected.first();
            for (auto const& file : directory.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase | QDir::LocaleAware)) {
                if (first.isEmpty() && Thumbnails::IsPicture(file))
                    first = file.filePath();
            }
            if (!first.isEmpty())
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ImageViewer"), QStringLiteral("--slide-show"), first });
        } };
    }
    if (XdgPaths::IsSince("7") && !IsVirtual() && !m_isSearching) {
        auto const selected = Selection();
        auto const folder = selected.size() == 1 && QFileInfo(selected.first()).isDir() ? selected.first() : selected.isEmpty() && !m_library ? m_path : QString();
        if (!folder.isEmpty())
            commands << Command { {}, tr("Include in library"), {}, [this, folder](QMenu& menu) { AddToLibraryMenu(menu, folder); } };
        if (selected.size() == 1 && QFileInfo(selected.first()).isDir()) {
            commands << Command { {}, tr("Add to Favorites"), [path = selected.first(), this] {
                auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                int next = 1;
                while (settings.Get("Favorites", "Place" + std::to_string(next)))
                    ++next;
                settings.Set("Favorites", "Place" + std::to_string(next), path.toStdString());
                settings.Save(XdgPaths::SettingsFile());
                UpdateLinks();
            } };
        }
        commands << Command { {}, tr("New folder"), trigger(m_newFolder) };
    }
    // Only what opens something has a picture there.
    for (qsizetype i = 0; XdgPaths::IsSince("7") && i < commands.size(); ++i) {
        if (i != 1 && commands[i].text != tr("Open") && commands[i].text != tr("Preview"))
            commands[i].icon = {};
    }
    m_commands->SetCommands(commands);
}

void MainWindow::UpdateDetails()
{
    if (!m_details)
        return;
    DetailsPane::Contents contents;
    auto const count = [](qsizetype number) { return number == 1 ? tr("1 item") : tr("%1 items").arg(number); };
    auto const selected = m_path == ComputerPlace || m_path == TrashPlace ? QStringList {} : Selection();
    contents.icon = IconOfPlace(IsLibrary() || m_category.startsWith(QLatin1String("Library-")) ? Here() : m_path);
    if (m_path == ControlPlace && ControlPages::IsElsewhere(m_category)) {
        bool const isGames = m_category == QLatin1String("Games");
        if (!m_category.startsWith(QLatin1String("Library-")))
            contents.icon = QIcon::fromTheme(isGames ? QStringLiteral("games-explorer") : QStringLiteral("vitre32-libraries"), QIcon::fromTheme(isGames ? QStringLiteral("applications-games") : QStringLiteral("folder-documents")));
        contents.title = count(m_pages->ItemCount());
    } else if (m_isSearching && selected.isEmpty()) {
        contents.icon = QIcon::fromTheme(QStringLiteral("system-search-files"), QIcon::fromTheme(QStringLiteral("system-search")));
        contents.title = count(m_results->topLevelItemCount());
        contents.subtitle = m_results->IsRunning() ? tr("Searching...") : QString();
    } else if (m_path == ComputerPlace && !m_isSearching) {
        auto const chosen = m_computer->selectionModel()->selectedIndexes();
        if (chosen.isEmpty()) {
            contents.title = QSysInfo::machineHostName();
            contents.fields << DetailsPane::Contents::Field { tr("System:"), QSysInfo::prettyProductName() };
            if (auto const processor = QString::fromStdString(SysInfo::CpuName()).simplified(); !processor.isEmpty())
                contents.fields << DetailsPane::Contents::Field { tr("Processor:"), processor };
            if (auto const memory = SysInfo::ReadMemory())
                contents.fields << DetailsPane::Contents::Field { tr("Memory:"), InfoPanel::ThreeDigits(qint64(memory->totalBytes)) };
        } else {
            for (auto const& volume : Volumes()) {
                if (volume.path != chosen.first().data(Qt::UserRole).toString())
                    continue;
                contents.icon = volume.icon;
                contents.title = volume.name;
                contents.subtitle = volume.type;
                contents.fields << DetailsPane::Contents::Field { tr("Space used:"), {}, volume.total > 0 ? 1 - double(volume.free) / double(volume.total) : 0 }
                                << DetailsPane::Contents::Field { tr("Space free:"), InfoPanel::ThreeDigits(volume.free) }
                                << DetailsPane::Contents::Field { tr("Total size:"), InfoPanel::ThreeDigits(volume.total) }
                                << DetailsPane::Contents::Field { tr("File system:"), QString::fromUtf8(QStorageInfo(volume.path).fileSystemType()) };
            }
        }
    } else if (m_path == TrashPlace && !m_isSearching) {
        auto const items = m_trashView->Selection();
        contents.title = items.isEmpty() ? count(m_trashView->Items().size()) : items.size() == 1 ? QFileInfo(items.first().original).fileName() : tr("%1 items selected").arg(items.size());
        if (items.size() == 1) {
            contents.fields << DetailsPane::Contents::Field { tr("Original location:"), QFileInfo(items.first().original).path() }
                            << DetailsPane::Contents::Field { tr("Date deleted:"), ShortDateTime(items.first().deleted) };
        }
    } else if (selected.size() == 1) {
        QFileInfo const file(selected.first());
        contents.icon = Launcher::IconForFile(file);
        contents.title = file.fileName();
        contents.subtitle = file.isDir() ? FolderType() : m_model->index(selected.first()).siblingAtColumn(FileModel::Type).data().toString();
        contents.fields << DetailsPane::Contents::Field { tr("Date modified:"), ShortDateTime(file.lastModified()) };
        if (!file.isDir())
            contents.fields << DetailsPane::Contents::Field { tr("Size:"), InfoPanel::ThreeDigits(file.size()) };
        if (Thumbnails::IsPicture(file)) {
            contents.picture = selected.first();
            if (auto const size = QImageReader(selected.first()).size(); size.isValid())
                contents.fields.insert(1, { tr("Dimensions:"), QStringLiteral("%1 x %2").arg(size.width()).arg(size.height()) });
        }
        if (file.birthTime().isValid())
            contents.fields << DetailsPane::Contents::Field { tr("Date created:"), ShortDateTime(file.birthTime()) };
    } else if (selected.size() > 1) {
        qint64 bytes = 0;
        for (auto const& path : selected)
            bytes += QFileInfo(path).isDir() ? 0 : QFileInfo(path).size();
        contents.title = tr("%1 items selected").arg(selected.size());
        contents.icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));
        contents.fields << DetailsPane::Contents::Field { tr("Size:"), InfoPanel::ThreeDigits(bytes) };
    } else {
        int rows = 0;
        for (auto const& folder : IsLibrary() ? m_library->Existing() : QStringList { m_path })
            rows += m_model->rowCount(m_model->index(folder));
        contents.title = count(rows);
    }
    m_details->Set(contents);
    m_preview->Set(m_showPreview->isChecked() && selected.size() == 1 ? selected.first() : QString());
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    // The glass of a maximized window is another.
    if (event->type() == QEvent::WindowStateChange && m_navigation)
        m_navigation->update();
}

// Everything moves at once. Otherwise there would be a picture in between with
// nothing where the menu was, which is black here.
void MainWindow::SetMenuShown(bool show)
{
    setUpdatesEnabled(false);
    m_menuBar->setVisible(show);
    for (auto* widget = m_menuBar->parentWidget(); widget; widget = widget == this ? nullptr : widget->parentWidget()) {
        if (widget->layout())
            widget->layout()->activate();
    }
    setUpdatesEnabled(true);
}

// Unless the user wants to see it always. Returns whether it was there.
bool MainWindow::HideMenu()
{
    if (!m_menuBar || m_menuBar->isHidden() || m_showMenu->isChecked())
        return false;
    SetMenuShown(false);
    CurrentView() ? CurrentView()->setFocus() : m_views->currentWidget()->setFocus();
    return true;
}

// The letters of the menus also count while the bar is hidden, wherever the focus
// is. A text field would take them.
bool MainWindow::OpenHiddenMenu(QKeyEvent const& event)
{
    if (!m_menuBar || !m_menuBar->isHidden() || event.modifiers() != Qt::AltModifier || event.text().isEmpty())
        return false;
    for (auto* menu : m_menuBar->actions()) {
        if (QKeySequence::mnemonic(menu->text()) != QKeySequence(Qt::ALT | Qt::Key(event.key())))
            continue;
        m_altAlone = false;
        SetMenuShown(true);
        m_menuBar->setActiveAction(menu);
        return true;
    }
    return false;
}

// Alt alone shows the menu until it is pressed again.
void MainWindow::keyPressEvent(QKeyEvent* event)
{
    m_altAlone = event->key() == Qt::Key_Alt;
    if (event->key() == Qt::Key_Escape && HideMenu())
        return;
    QMainWindow::keyPressEvent(event);
}

void MainWindow::keyReleaseEvent(QKeyEvent* event)
{
    if (std::exchange(m_altAlone, false) && event->key() == Qt::Key_Alt && m_menuBar && !m_showMenu->isChecked()) {
        if (!HideMenu()) {
            SetMenuShown(true);
            m_menuBar->setFocus();
        }
        return;
    }
    QMainWindow::keyReleaseEvent(event);
}

}
