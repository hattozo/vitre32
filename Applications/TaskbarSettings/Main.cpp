// SPDX-License-Identifier: BSD-2-Clause
#include "AdvancedTab.h"
#include "ClockTab.h"
#include "GeneralTab.h"
#include "SevenTabs.h"
#include "StartButtonTab.h"
#include "WorkspacesTab.h"
#include "XpTabs.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Taskbar Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.TaskbarSettings"));
    OnlyOne onlyOne(QStringLiteral("TaskbarSettings"));
    if (!onlyOne.Start())
        return 0;
    SettingsWindow window(QCoreApplication::translate("TaskbarSettings", "Taskbar and Start Menu Properties"));
    if (XdgPaths::IsSince("7")) {
        window.SetSize(403, 426);
        window.AddTab(new SevenTaskbarTab, QCoreApplication::translate("TaskbarSettings", "Taskbar"), QStringLiteral("taskbar"));
        window.AddTab(new SevenStartTab, QCoreApplication::translate("TaskbarSettings", "Start Menu"), QStringLiteral("start"));
        window.AddTab(new SevenToolbarsTab, QCoreApplication::translate("TaskbarSettings", "Toolbars"), QStringLiteral("toolbars"));
        window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : QString());
        window.show();
        return app.exec();
    }
    bool const isXp = XdgPaths::Edition() == "XP";
    isXp ? window.SetSize(404, 454) : window.SetSize(339, 375);
    auto* general = new GeneralTab;
    auto* clock = new ClockTab;
    QObject::connect(general, &GeneralTab::SecondsChosen, clock, &ClockTab::ShowSeconds);
    QObject::connect(clock, &ClockTab::SecondsShown, general, &GeneralTab::SetSeconds);
    if (isXp) {
        delete general; // its pages are other ones
        window.AddTab(new XpTaskbarTab, QCoreApplication::translate("TaskbarSettings", "Taskbar"), QStringLiteral("general"));
        window.AddTab(new XpStartTab, QCoreApplication::translate("TaskbarSettings", "Start Menu"), QStringLiteral("menu"));
    } else {
        window.AddTab(general, QCoreApplication::translate("TaskbarSettings", "General"), QStringLiteral("general"));
    }
    window.AddTab(new AdvancedTab, isXp ? QCoreApplication::translate("TaskbarSettings", "Classic Menu") : QCoreApplication::translate("TaskbarSettings", "Advanced"), QStringLiteral("advanced"));
    window.AddTab(new StartButtonTab, QCoreApplication::translate("TaskbarSettings", "Start Button"), QStringLiteral("start"));
    window.AddTab(clock, QCoreApplication::translate("TaskbarSettings", "Clock"), QStringLiteral("clock"));
    window.AddTab(new WorkspacesTab, QCoreApplication::translate("TaskbarSettings", "Virtual Desktops"), QStringLiteral("workspaces"));
    window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : QString());
    window.show();
    return app.exec();
}
