// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GroupedFiles.h"

#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/FileModel.h>

#include "FolderOptions.h"

#include <LibVitreShell/Launcher.h>

#include <QHash>
#include <QMainWindow>

class QAbstractItemView;
class QActionGroup;
class QLabel;
class QLineEdit;
class QMenu;
class QMenuBar;
class QItemSelectionModel;
class QListView;
class QStackedWidget;
class QTabBar;
class QStandardItemModel;
class QToolBar;
class QTreeView;

#include "PanelCategories.h"

#include <LibVitreShell/Connections.h>

namespace Vitre {

class FileTiles;
class FileTable;

class AddressBar;
class FolderTree;
class InfoPanel;
class TaskPane;
class TileView;
class VistaIcons;
class CommandBar;
class ControlPages;
class DetailsPane;
class FoldersTitle;
class LibraryBar;
class OnlyOne;
class LinksPane;
class NavigationBar;
class PreviewPane;
class SearchResults;
class TrashView;
class UnmountedDrives;

class SearchCompanion;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    // Whether the tree is shown is up to the settings, and to `withFolders`
    // until the user has chosen.
    explicit MainWindow(QString const& path, bool withFolders = false);
    ~MainWindow() override;
    // Whether another window shows this page of the Control Panel, which is in front then
    static bool IsShown(QString const& place);
    // With one tab, nothing shows that there could be more, as Windows 2000 has
    // none.
    void OpenTab(QString const& path, bool inBackground = false);
    // Pastes as soon as the clipboard can be read.
    void PasteOnceActive();
    void Trash(QStringList const& files); // after a question since Windows Vista
    void SelectFiles(QStringList const&); // in the folder that is shown

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void changeEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;

private:
    QSize m_plainSize; // while it isn't maximized
    bool m_isRestoring { false };
    void WindowStateChanged(Qt::WindowStates before);
    // All tabs share the views. This is what differs.
    struct Tab {
        QString path;
        QStringList history;
        int position { -1 };
        QStringList selection;
        int scroll { 0 };
    };
    void CreateTabs();
    void ShowTab(int index);
    void CloseTab(int index);
    void StepTab(int step);
    void NameTab(int index, QString const& path);
    QAbstractItemView* ViewOf(QObject const* viewport) const;
    bool MiddleClicked(QObject*, QPoint);
    void CreateViews();
    void CreateActions();
    void CreateToolBars();
    // What only Windows Vista has: MainWindowVista.cpp
    void CreateVistaBars();
    void CreateVistaPane();
    void LayOutLikeVista();
    void FitVista();
    void PaintVista(); // in the colors of the visual style // what is shown around the files at this place
    void UpdateCommands();
    void UpdateDetails();
    void UpdateLinks();
    void Search(QString const& text);
    static bool HasClassicControl();
    static void SetClassicControl(bool);
    void EndSearch();
    void MakeResults();
    void MakeSearchBar(); // of Windows 2000 and XP, which only has one if the user wants it
    QAction* m_searchBar { nullptr }; // in m_location
    QAction* m_addressAction { nullptr };
    QLineEdit* m_searchText { nullptr };
    void SetMenuShown(bool);
    bool HideMenu();
    bool OpenHiddenMenu(QKeyEvent const&);
    bool IsSearching() const { return m_isSearching; }
    void ShowComputer();
    QStringList DrivesNow() const;
    void MountDrive(QString const& place, bool opens = true);
    UnmountedDrives* m_unmounted { nullptr };
    QStringList m_drivesShown;
    void ShowControlPanel();
    void ShowCategories();
    static QString CategoryOf(DesktopEntry const&);
    static QString NameOfCategory(QString const& id);
    void OpenCategory(QString const& id);
    void ShowCategory();
    void ShowConnections();
    void ShowCompanion(bool); // of the search in Windows XP
    Connection const* ChosenConnection() const;
    void ShowTrash();
    void DescribeTrash();
    // My Computer, the Control Panel and the Recycle Bin, which are no directories.
    bool IsVirtual() const;
    void CopyOrMoveTo(bool move);
    void SetUpView(QAbstractItemView&);
    void SetView(int number, bool settingsChanged = true);
    QList<QAction*> ViewsInOrder() const; // as in the menus
    QAbstractItemView* CurrentView() const;

    int PageOfView() const;
    void LoadGroups();
    void LoadView(); // how this folder was shown the last time
    void SaveView();
    void ApplyView(bool toAll); // or forgets those of all folders
    void SetGroups(GroupBy, bool descends);
    void AddArrangements(QMenu&); // of a library
    void AddGroups(QMenu&);
    // With the page of the Control Panel, or the library
    QString Here() const;
    // Whether a library itself is open, and not a folder in it
    bool IsLibrary() const;
    void ShowLibraryBar();
    void AddToLibraryMenu(QMenu&, QString const& folder);

    // With a file, its directory is shown and the file selected.
    void Navigate(QString const& path, bool remember = true);
    void GoInHistory(int step);
    void LocationChanged();
    void SelectWhenListed(QString const& path);
    QString ParentOf(QString const& path) const;

    void Open(QModelIndex const&);
    void Open(QFileInfo const&);
    void Create(QString const& name, bool directory);
    void Rename();
    void RenameTo(QString const& path, QString const& name);
    void CopyToClipboard(bool cut);
    void CopyToClipboard(bool cut, QStringList const& files);
    void Paste();
    void PasteInto(QString const& directory);
    void ShowCut();
    void Trash();
    void UndoOrRedo(bool undo);
    void DeleteForever();
    void ShowProperties();
    void AddOrders(QMenu&);
    void ShowContextMenu(QAbstractItemView&, QPoint);
    void ShowTreeMenu(QPoint);
    void AddArchiveMenus(QMenu&);
    void FillFavorites(QMenu&);
    QStringList Selection() const;
    void UpdateActions();
    void UpdateStatus();
    void UpdateInfo();
    void UpdateTasks();
    enum class Media { None, Pictures, Music, Videos };
    Media MediaHere() const; // what most files of this folder are, in Windows XP
    void SetBackground();
    void SetWallpaper(QString const& path);
    mutable QString m_mediaOf;
    mutable Media m_media { Media::None };
    void FitInfo();
    void ApplyOptions();
    void OpenFolder(QString const& path);

    Launcher m_launcher;
    bool const m_isVista;
    bool m_startWithFolders;
    FolderOptions m_options;
    FileModel* m_model;
    QItemSelectionModel* m_selection;
    QTreeView* m_tree;
    FolderTree* m_folders;
    QWidget* m_pane; // around the tree
    QStackedWidget* m_views;
    QListView* m_icons;
    GroupedFiles* m_grouped { nullptr }; // since Windows Vista
    FileTable* m_table;
    bool m_fitColumns { false }; // once the files are listed
    QToolBar* m_tools { nullptr };
    QToolBar* m_location { nullptr };
    QListView* m_list;
    FileTiles* m_tiles { nullptr }; // of Windows XP
    QListView* m_computer; // the disks, and the Control Panel
    QStandardItemModel* m_computerModel;
    InfoPanel* m_info { nullptr };
    TaskPane* m_tasks { nullptr }; // instead of it in Windows XP
    QListView* m_control;    // the programs that change settings
    QStandardItemModel* m_controlModel;
    TileView* m_categories; // of it, in Windows XP
    QAction* m_allFolders { nullptr }; // in Windows 7, where the pane has no title for them
    QStandardItemModel* m_categoryModel;
    QString m_category; // the one that is open
    CategoryPage* m_categoryPage { nullptr }; // of Windows XP
    PanelCategory m_shownCategory;
    SearchCompanion* m_companion { nullptr };
    QAction* m_showCompanion { nullptr };
    TileView* m_connections { nullptr }; // Network Connections of Windows XP
    QStandardItemModel* m_connectionModel { nullptr };
    ConnectionWatcher* m_connectionWatcher { nullptr };
    std::optional<Library> m_library; // of Windows 7, in which this folder is
    LibraryBar* m_libraryBar { nullptr };
    // The page of the Control Panel that this window shows, so that nobody opens it twice
    std::unique_ptr<OnlyOne> m_shownPage;
    QString m_shownName;
    TrashView* m_trashView;
    AddressBar* m_address { nullptr };
    NavigationBar* m_navigation { nullptr };
    CommandBar* m_commands { nullptr };
    QMenuBar* m_menuBar { nullptr };
    LinksPane* m_links { nullptr };
    FoldersTitle* m_foldersTitle { nullptr };
    DetailsPane* m_details { nullptr };
    PreviewPane* m_preview { nullptr };
    VistaIcons* m_vistaIcons { nullptr };
    ControlPages* m_pages { nullptr };
    QWidget* m_classicControl { nullptr };
    SearchResults* m_results { nullptr };
    bool m_isSearching { false };
    bool m_showsPane { true };
    bool m_hasPictures { false }; // in this folder
    bool m_altAlone { false };
    QAction* m_showNavigation { nullptr };
    QAction* m_showDetails { nullptr };
    QAction* m_showPreview { nullptr };
    QAction* m_showMenu { nullptr };
    QAction* m_refresh { nullptr };
    QLabel* m_status;
    QLabel* m_sizes;
    QLabel* m_zone;
    QString m_path;
    QString m_toSelect; // once the model has found it
    QStringList m_alsoSelect;
    bool m_editSelected { false };
    QTabBar* m_tabBar; // whose data are the keys of m_tabs
    QHash<int, Tab> m_tabs;
    int m_tab { 0 };
    int m_lastTab { 0 };
    QStringList m_history;
    int m_position { -1 };

    QAction* m_back;
    QAction* m_forward;
    QAction* m_up;
    QAction* m_home;
    QAction* m_terminal;
    QAction* m_newFolder;
    QAction* m_newFile;
    QAction* m_run; // only for programs and scripts
    QAction* m_open;
    QAction* m_openInTab;
    QAction* m_rename;
    QAction* m_undo;
    QAction* m_redo;
    QAction* m_trash;
    QAction* m_delete;
    QAction* m_cut;
    QAction* m_copy;
    QAction* m_copyPath;
    QAction* m_paste;
    QAction* m_selectAll;
    QAction* m_properties;
    QAction* m_showHidden;
    QAction* m_showFolders;
    QAction* m_copyTo;
    QAction* m_moveTo;
    QAction* m_searchHere;
    QActionGroup* m_viewActions;
    bool m_isLoadingView { true }; // so nothing that changes is the wish of the user
    QAction* m_restore;
    QAction* m_emptyTrash;
    QList<QAction*> m_fileOnly; // of the menu File
    QList<QAction*> m_trashOnly;
};

}
