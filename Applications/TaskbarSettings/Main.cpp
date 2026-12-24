// SPDX-License-Identifier: BSD-2-Clause
#include "AdvancedTab.h"
#include "ClockTab.h"
#include "GeneralTab.h"
#include "StartButtonTab.h"
#include "WorkspacesTab.h"

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Taskbar Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.TaskbarSettings"));
    SettingsWindow window(QCoreApplication::translate("TaskbarSettings", "Taskbar and Start Menu Properties"));
    window.setFixedSize(339, 375);
    window.AddTab(new GeneralTab, QCoreApplication::translate("TaskbarSettings", "General"), QStringLiteral("general"));
    window.AddTab(new AdvancedTab, QCoreApplication::translate("TaskbarSettings", "Advanced"), QStringLiteral("advanced"));
    window.AddTab(new StartButtonTab, QCoreApplication::translate("TaskbarSettings", "Start Button"), QStringLiteral("start"));
    window.AddTab(new ClockTab, QCoreApplication::translate("TaskbarSettings", "Clock"), QStringLiteral("clock"));
    window.AddTab(new WorkspacesTab, QCoreApplication::translate("TaskbarSettings", "Virtual Desktops"), QStringLiteral("workspaces"));
    window.show();
    return app.exec();
}
