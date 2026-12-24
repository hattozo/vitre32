// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileModel.h"

#include <LibVitre32Shell/Launcher.h>

#include <QMainWindow>

class QAbstractItemView;
class QActionGroup;
class QColumnView;
class QLabel;
class QItemSelectionModel;
class QListView;
class QStackedWidget;
class QToolBar;
class QTreeView;

class QToolBar;

namespace Vitre32 {

class FileTable;

class PathBar;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QString const& path);

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    void CreateViews();
    void CreateActions();
    void SetUpView(QAbstractItemView&);
    void SetView(int number, bool settingsChanged = true);
    QAbstractItemView* CurrentView() const;

    // With a file, its directory is shown and the file selected.
    void Navigate(QString const& path, bool remember = true);
    void GoInHistory(int step);
    void LocationChanged();
    void SelectWhenListed(QString const& path);
    QString ParentOf(QString const& path) const;

    void Open(QModelIndex const&);
    void Create(QString const& name, bool directory);
    void Rename();
    void CopyToClipboard(bool cut);
    void Paste();
    void Trash();
    void DeleteForever();
    void ShowProperties();
    void ShowContextMenu(QAbstractItemView&, QPoint);
    QStringList Selection() const;
    void UpdateActions();
    void UpdateStatus();

    Launcher m_launcher;
    FileModel* m_model;
    FileModel* m_directories; // for the tree, which shows nothing else
    QItemSelectionModel* m_selection;
    QTreeView* m_tree;
    QStackedWidget* m_views;
    QListView* m_icons;
    FileTable* m_table;
    bool m_fitColumns { false }; // once the files are listed
    QToolBar* m_tools;
    QToolBar* m_location;
    QColumnView* m_columns;
    PathBar* m_pathBar;
    QLabel* m_status;
    QString m_path;
    QString m_toSelect; // once the model has found it
    bool m_editSelected { false };
    QStringList m_history;
    int m_position { -1 };

    QAction* m_back;
    QAction* m_forward;
    QAction* m_up;
    QAction* m_home;
    QAction* m_terminal;
    QAction* m_newFolder;
    QAction* m_newFile;
    QAction* m_open;
    QAction* m_rename;
    QAction* m_trash;
    QAction* m_delete;
    QAction* m_cut;
    QAction* m_copy;
    QAction* m_copyPath;
    QAction* m_paste;
    QAction* m_selectAll;
    QAction* m_properties;
    QAction* m_showHidden;
    QActionGroup* m_viewActions;
};

}
