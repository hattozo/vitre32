// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QStringList>

#include "Libraries.h"

#include <atomic>
#include <memory>
#include <optional>

class QAbstractItemView;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QSplitter;
class QStackedWidget;
class QStandardItemModel;
class QStringListModel;
class QToolButton;
class QTreeView;

namespace Vitre {

class FileDialogFrame;
class FileModel;
class FileProxy;
class PathBar;
class PlacesTree;
class Thumbnails;

struct FileFilter {
    QString name;         // "Pictures"
    QStringList patterns; // "*.png"; none for all files
    QStringList mimeTypes {};
};

// Opens and saves files for all programs. It is as convenient as the dialog of
// Windows Vista and 7, with the look of the current style: a tree of places at
// the left, a path to click on, search, previews of pictures, and several views. It
// remembers its size, view and the last directory.
class FileDialog final : public QDialog {
    Q_OBJECT
public:
    enum class Mode { Open, OpenSeveral, Directory, Save };
    enum class View { Thumbnails, Icons, List, Details };

    explicit FileDialog(Mode, QWidget* parent = nullptr);
    ~FileDialog() override;

    // Anything that is missing or no directory means the last one.
    void SetDirectory(QString const&);
    QString Directory() const { return m_directory; }
    void SetName(QString const&); // what to save as, or to select
    void SetFilters(QList<FileFilter>, int current = 0);
    int CurrentFilter() const;
    void SetFilter(int);
    void SetAcceptLabel(QString const&);
    void SetDefaultSuffix(QString const& suffix) { m_suffix = suffix; }
    void SetConfirmOverwrite(bool confirm) { m_confirmOverwrite = confirm; }
    // Below everything else, for what a program wants to know in addition
    void AddExtra(QWidget*);

    // What the user has chosen, or would now. Absolute paths.
    QStringList Files() const;

    // "Pictures (*.png *.jpg)", as Qt has them
    static FileFilter ParseFilter(QString const&);

Q_SIGNALS:
    void DirectoryChanged(QString const&);
    void FilterChanged(int);
    void CurrentChanged(QString const& path);

protected:
    void done(int) override;
    void keyPressEvent(QKeyEvent*) override;
    void showEvent(QShowEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    QWidget* MakeBar();
    void MakeButtons();
    void LayOut(QPushButton& cancel);
    void LayOutFrame(QPushButton& cancel);
    void Navigate(QString const& path, bool remember = true);
    void GoInHistory(int step);
    void ShowRecent();
    void Search(QString const& words);
    void ShowFound(QIcon const&, QString const& title);
    void Found(QStringList const& paths);
    void SetView(View);
    void SetModel(bool found);
    QAbstractItemView* CurrentView() const;
    QString PathOf(QModelIndex const&) const;
    QStringList Selected() const;
    void SelectionChanged();
    void Activated(QModelIndex const&);
    void ShowContextMenu(QPoint);
    void NewFolder();
    void MoveToTrash();
    // As in Explorer
    void Copy(bool isCut);
    void Paste();
    void PasteInto(QString const& directory, QStringList const& files, bool isMove);
    static bool CanPaste();
    void Refresh();
    void ShowProperties();
    bool HandleDrop(QAbstractItemView&, QEvent&);
    void Accept();
    void Finish(QStringList const& files);
    QString WithSuffix(QString const& path) const;

    // Folders, and what is none: Computer, libraries and what was used lately
    void GoTo(QString const& place, bool remember = true);
    static bool IsPlace(QString const& path); // no folder, but one can go there
    void ShowPlaces(QString const& place, QStringList const& paths);
    void TellFrame(QString const& title, bool isLoading);
    void changeEvent(QEvent*) override;

    std::unique_ptr<FileDialogFrame> const m_frame; // since Windows Vista
    std::optional<Library> m_library;
    QString m_place; // where it is, if that is no folder
    QList<QAbstractItemView*> m_allViews;
    Mode const m_mode;
    QString m_directory;
    QStringList m_history;
    qsizetype m_position { -1 };
    QList<FileFilter> m_filters;
    QString m_suffix;
    bool m_confirmOverwrite { true };
    QStringList m_chosen;
    View m_view { View::List };
    bool m_isFound { false };        // showing files of many directories
    bool m_hasTyped { false };       // the name is the user's own
    QString m_newFolder;             // to be renamed when it appears
    std::shared_ptr<std::atomic<bool>> m_stopSearch;

    FileModel* m_model;
    QStandardItemModel* m_found;
    FileProxy* m_proxy;
    Thumbnails* m_thumbnails;

    QToolButton* m_back;
    QToolButton* m_forward;
    QToolButton* m_up;
    PathBar* m_path { nullptr };
    QLineEdit* m_search;
    PlacesTree* m_places { nullptr };
    QSplitter* m_middle;
    QStackedWidget* m_views;
    QListView* m_icons;
    QTreeView* m_table;
    QLabel* m_empty;
    QLineEdit* m_name;
    QStringListModel* m_names;
    QComboBox* m_filter;
    QPushButton* m_accept;
    QWidget* m_extras;
};

}
