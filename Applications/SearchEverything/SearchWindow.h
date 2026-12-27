// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ResultList.h"

#include <LibVitreShell/Launcher.h>

#include <QMainWindow>

class QActionGroup;
class QLabel;
class QLineEdit;

namespace Vitre {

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
    void Search(bool keepsPlace);
    void ShowStatus();
    void ShowMenu(QPoint at);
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
};

}
