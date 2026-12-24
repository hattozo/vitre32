// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Applets.h"
#include <LibVitreShell/Launcher.h>
#include "StartMenu.h"
#include "TaskButton.h"

#include <LibVitreWayland/ShellClient.h>

#include <QHash>
#include <QTimer>
#include <QWidget>

class QHBoxLayout;
class QMouseEvent;
class QEnterEvent;

namespace Vitre {

class ButtonSorter;
class QuickLaunch;

class TaskbarWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 28;

    TaskbarWindow();

    // Once it is shown: where it is and whether it hides, from the settings.
    void PlaceItself();

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    void AddTray(QHBoxLayout&);
    void ApplyPlace();
    void Slide(); // one step in or out
    void AddWindow(ShellWindow*);
    void ReturnFocus();
    void LoadStartButton();
    void RemoveWindow(ShellWindow*);
    void ShowWindowMenu(ShellWindow*, QPoint);
    void OpenSystemMenu();

    ShellClient m_shell;
    Launcher m_launcher;
    SystemApplets m_applets;
    TaskButton* m_startButton;
    StartMenu* m_menu;
    QuickLaunch* m_quickLaunch;
    QWidget* m_quickLaunchGripper;
    QHBoxLayout* m_windowLayout;
    ButtonSorter* m_sorter;
    QHash<ShellWindow*, TaskButton*> m_buttons;
    QTimer m_slide;
    bool m_onTop { true };
    bool m_autoHide { false };
    int m_hidden { 0 }; // how many of its rows are below the screen
};

}
