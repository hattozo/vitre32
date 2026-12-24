// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Applets.h"
#include <LibVitre32Shell/Launcher.h>
#include "SystemMenu.h"
#include "TaskButton.h"

#include <LibVitre32Wayland/ShellClient.h>

#include <QHash>
#include <QWidget>

class QHBoxLayout;
class QMouseEvent;

namespace Vitre32 {

class ButtonSorter;
class QuickLaunch;

class TaskbarWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 28;

    TaskbarWindow();

protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void AddTray(QHBoxLayout&);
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
    SystemMenu* m_menu;
    QuickLaunch* m_quickLaunch;
    QHBoxLayout* m_windowLayout;
    ButtonSorter* m_sorter;
    QHash<ShellWindow*, TaskButton*> m_buttons;
};

}
