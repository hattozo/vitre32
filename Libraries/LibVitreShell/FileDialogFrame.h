// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

class QAbstractItemView;
class QComboBox;
class QDialog;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;
class QTreeView;
class QWidget;

namespace Vitre {

struct Library;

// How the file dialog looks: since Windows Vista it is made of what Explorer is made of,
// which LibVitreExplorer has. The dialog decides everything, and tells its frame.
class FileDialogFrame {
public:
    enum class Kind { Open, Save, Directory };
    struct Parts {
        QDialog& dialog;
        Kind kind;
        QStackedWidget& views;
        QLineEdit& name;
        QComboBox& filter;
        QPushButton& accept;
        QPushButton& cancel;
        QWidget& extras; // of the program, hidden without any
        std::function<void(QString const& place)> go;
        std::function<void(int step)> goInHistory;
        std::function<QStringList()> history;
        std::function<int()> position;
        std::function<void(QString const& words)> search;
        std::function<void()> refresh;
        std::function<void()> newFolder;
        std::function<void()> rename;
        std::function<void()> moveToTrash;
        std::function<void(bool isCut)> copy;
        std::function<void()> paste;
        std::function<bool()> canPaste;
        std::function<void()> selectAll; // null if only one file is wanted
        std::function<void()> properties;
        std::function<QStringList()> selected;
        std::function<bool()> showsHidden;
        std::function<void(bool)> showHidden;
    };
    struct Place {
        QString path;  // a folder, or a place such as "computer:/"
        QString title; // of a search, or empty
        std::optional<Library> const& library;
        bool isLoading { false };
    };
    virtual ~FileDialogFrame() = default;

    virtual QListView* MakeIcons() = 0;
    virtual QTreeView* MakeTable() = 0;
    virtual QList<QAbstractItemView*> MakeOthers() = 0;
    // Once the views have their model
    virtual void LayOut(Parts const&) = 0;
    virtual void Show(Place const&) = 0;
    virtual void Loaded() = 0;
    virtual void SelectionChanged() = 0;
    virtual void AcceptLabelChanged() = 0;
    virtual void ExtrasChanged() = 0;
    virtual void Save() = 0; // its size and so on

    // Whoever shows dialogs of all programs sets this.
    using Maker = std::function<std::unique_ptr<FileDialogFrame>()>;
    static Maker& Make();
};

}
