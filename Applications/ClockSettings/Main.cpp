// SPDX-License-Identifier: BSD-2-Clause
#include "ClockTab.h"

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Clock Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.ClockSettings"));
    SettingsWindow window(QCoreApplication::translate("ClockSettings", "Clock Settings"), nullptr, SettingsWindow::DefaultsButton::Yes);
    window.AddTab(new ClockTab, QCoreApplication::translate("ClockSettings", "Clock"), QStringLiteral("clock"));
    window.show();
    return app.exec();
}
