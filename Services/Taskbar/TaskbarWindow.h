// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Applets.h"
#include <LibSereneShell/Launcher.h>
#include "SystemMenu.h"
#include "TaskButton.h"

#include <LibSereneWayland/ShellClient.h>

#include <QHash>
#include <QWidget>

class QHBoxLayout;

namespace Serene {

class TaskbarWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 28;

    TaskbarWindow();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void AddQuickLaunch(QHBoxLayout&);
    void AddTray(QHBoxLayout&);
    void AddWindow(ShellWindow*);
    void RemoveWindow(ShellWindow*);
    void ShowWindowMenu(ShellWindow*, QPoint);
    void OpenSystemMenu();

    ShellClient m_shell;
    Launcher m_launcher;
    SystemApplets m_applets;
    TaskButton* m_startButton;
    SystemMenu* m_menu;
    QHBoxLayout* m_windowLayout;
    QHash<ShellWindow*, TaskButton*> m_buttons;
};

}
