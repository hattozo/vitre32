// SPDX-License-Identifier: BSD-2-Clause
#include "DateTab.h"
#include "InternetTab.h"
#include "SevenTabs.h"
#include "ZoneTab.h"

#include <LibVitreCore/ForEdition.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Clock Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.ClockSettings"));
    OnlyOne onlyOne(QStringLiteral("ClockSettings"));
    if (!onlyOne.Start())
        return 0;
    SettingsWindow window(ForEdition(QCoreApplication::translate("ClockSettings", "Date/Time Properties"), QCoreApplication::translate("ClockSettings", "Date and Time Properties"), QCoreApplication::translate("ClockSettings", "Date and Time")));
    if (XdgPaths::IsSince("7")) {
        window.setFixedSize(446, 446);
        window.AddTab(new SevenDateTab, QCoreApplication::translate("ClockSettings", "Date and Time"), QStringLiteral("date"));
        window.AddTab(new SevenClocksTab, QCoreApplication::translate("ClockSettings", "Additional Clocks"), QStringLiteral("clocks"));
        window.AddTab(new SevenInternetTab, QCoreApplication::translate("ClockSettings", "Internet Time"), QStringLiteral("internet"));
        window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : QString());
        window.show();
        return app.exec();
    }
    window.SetSize(398, 316);
    window.AddTab(new DateTab, QCoreApplication::translate("ClockSettings", "Date && Time"), QStringLiteral("date"));
    window.AddTab(new ZoneTab, QCoreApplication::translate("ClockSettings", "Time Zone"), QStringLiteral("zone"));
    window.AddTab(new InternetTab, QCoreApplication::translate("ClockSettings", "Internet Time"), QStringLiteral("internet"));
    window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : QString());
    window.show();
    return app.exec();
}
