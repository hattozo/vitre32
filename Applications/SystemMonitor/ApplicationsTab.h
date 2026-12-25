// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QWidget>

class QAction;
class QPushButton;
class QTreeWidget;

namespace Vitre {

class ShellClient;
class ShellWindow;

// The windows, and whether their programs still react.
class ApplicationsTab final : public QWidget {
    Q_OBJECT
public:
    ApplicationsTab();

    void Update(); // asks all of them
    void NewTask();

Q_SIGNALS:
    void GoToProcess(int pid);
    void SwitchedTo(); // Task Manager gets out of the way

private:
    void Add(ShellWindow&);
    ShellWindow* Selected() const;
    void SwitchTo();
    void UpdateButtons();
    void ShowMenu(QPoint);

    Launcher m_launcher;
    ShellClient* m_shell;
    QTreeWidget* m_list;
    QPushButton* m_end;
    QPushButton* m_switch;
};

}
