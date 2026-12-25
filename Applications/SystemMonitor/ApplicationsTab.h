// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QDeadlineTimer>
#include <QWidget>

class QAbstractItemView;
class QListView;
class QStackedLayout;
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
    void Arrange(int arrangement); // of ShellClient
    // The next window of this program, if it comes soon, stays in front of
    // others like Task Manager does.
    void KeepNextAbove(QString const& program, bool isWanted);
    void MinimizeSelected();
    void MaximizeSelected();
    void BringToFront();
    enum class View { LargeIcons, SmallIcons, Details };
    void SetView(View);

Q_SIGNALS:
    void FoundOwnWindow(Vitre::ShellWindow*);
    void GoToProcess(int pid);
    void SwitchedTo(); // Task Manager gets out of the way

private:
    void Add(ShellWindow&);
    ShellWindow* Selected() const;
    void SwitchTo();
    void UpdateButtons();
    void ShowMenu(QAbstractItemView&, QPoint);
    void HideOwn();

    Launcher m_launcher;
    ShellClient* m_shell;
    QString m_nextAbove;
    QDeadlineTimer m_nextAboveUntil;
    QTreeWidget* m_list;
    QListView* m_icons; // shows the same
    QStackedLayout* m_views;
    QPushButton* m_end;
    QPushButton* m_switch;
};

}
