// SPDX-License-Identifier: BSD-2-Clause
#include "StartButtonTab.h"

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Taskbar Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.TaskbarSettings"));
    SettingsWindow window(QCoreApplication::translate("TaskbarSettings", "Taskbar Settings"), nullptr, SettingsWindow::DefaultsButton::Yes);
    window.AddTab(new StartButtonTab, QCoreApplication::translate("TaskbarSettings", "Start Button"), QStringLiteral("start"));
    window.show();
    return app.exec();
}
