// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Applets.h"
#include <LibVitreShell/Launcher.h>
#include "StartMenu.h"
#include "OrbMenu.h"
#include "StartPanel.h"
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
class Thumbnail;
class GroupMenu;

class TaskbarWindow final : public QWidget {
    Q_OBJECT
public:
    // With pictures, or as in Windows 2000
    static bool HasSkin();
    static int Height();
    // With what is above it: the Start button of Windows Vista
    static int WindowHeight();

    TaskbarWindow();

    // Once it is shown: where it is and whether it hides, from the settings.
    void PlaceItself();

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void showEvent(QShowEvent*) override;
    void resizeEvent(QResizeEvent*) override;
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
    void ApplySkin();
    QMenu* CurrentMenu() const;
    void RemoveWindow(ShellWindow*);
    void ShowWindowMenu(ShellWindow*, QPoint);
    void OpenSystemMenu();
    void ApplyGlass();
    // In Windows Vista, the windows of a program share a button if there are too
    // many of them.
    void Regroup();
    QString ProgramOf(ShellWindow const&) const;
    QList<ShellWindow*> WindowsOf(QString const& program) const;
    TaskButton* MakeGroupButton(QString const& program);
    void OpenGroup(QString const& program);
    void ShowGroupMenu(QString const& program, QPoint);
    bool HoverButton(QObject*, QEvent*);

    ShellClient m_shell;
    Launcher m_launcher;
    SystemApplets m_applets;
    TaskButton* m_startButton;
    StartMenu* m_menu;
    StartPanel* m_panel; // instead of it in Windows XP
    OrbMenu* m_orbMenu;  // and in Windows Vista
    QWidget* m_tray;
    QWidget* m_secondGripper;
    QuickLaunch* m_quickLaunch;
    QWidget* m_quickLaunchGripper;
    QHBoxLayout* m_windowLayout;
    ButtonSorter* m_sorter;
    QHash<ShellWindow*, TaskButton*> m_buttons;
    QHash<QString, TaskButton*> m_groups; // by program
    Thumbnail* m_thumbnail;
    QTimer m_regroup;
    QTimer m_slide;
    int m_placedHeight { 0 };
    bool m_onTop { true };
    bool m_autoHide { false };
    int m_hidden { 0 }; // how many of its rows are below the screen
};

}
