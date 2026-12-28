// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ResultList.h"

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QMainWindow>

class QActionGroup;
class QComboBox;
class QMenu;
class QSplitter;
class QTimer;
class QLabel;
class QLineEdit;

namespace Vitre {

class PreviewPane;

// Finds any file of the computer by its name while one types. As Windows has no such
// program, this has the layout of a well-known one, with the controls of each version.
class EverythingWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit EverythingWindow(QString const& text);

    void SearchFor(QString const& text);

protected:
    void closeEvent(QCloseEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void MakeMenus();
    void MakeViewMenu();
    void Remember(char const* key, std::string const& value);
    void SetZoom(int percent);
    void GoInHistory(int step);
    void KeepInHistory();
    void FindOwnWindow();
    void SetOnTop();
    void Search(bool keepsPlace);
    void ShowStatus();
    void ShowMenu(QPoint at);
    void AddOpenWith(QMenu&);
    void Open(QString const& path);
    void OpenFolders(); // with the files in them
    void MoveToTrash();
    void Rename();

    Launcher m_launcher;
    FileIndex m_index;
    QLineEdit* m_input;
    ResultList* m_list;
    QLabel* m_status;
    QLabel* m_state;
    QActionGroup* m_kinds; // everything, files or folders
    QAction* m_matchCase;
    QAction* m_wholeWord;
    QAction* m_matchPath;
    QAction* m_regex;
    QList<QAction*> m_needSelection;
    bool m_keepsPlace { false }; // for the next answer
    bool m_isPossible { true };
    double m_milliseconds { 0 };
    QComboBox* m_filters; // the same as m_kinds
    PreviewPane* m_preview;
    QSplitter* m_middle;
    ShellClient m_shell;
    ShellWindow* m_window { nullptr };
    enum class OnTop { Never, Always, WhileSearching } m_onTop { OnTop::Never };
    int m_zoom { 100 };
    QStringList m_history;
    qsizetype m_place { -1 }; // in it
    QTimer* m_settled;        // once the user has stopped to type
};

}
