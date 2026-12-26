// SPDX-License-Identifier: BSD-2-Clause
#include "DateTab.h"
#include "InternetTab.h"
#include "ZoneTab.h"

#include <LibVitreCore/ForEdition.h>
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
    window.SetSize(398, 316);
    window.AddTab(new DateTab, QCoreApplication::translate("ClockSettings", "Date && Time"), QStringLiteral("date"));
    window.AddTab(new ZoneTab, QCoreApplication::translate("ClockSettings", "Time Zone"), QStringLiteral("zone"));
    window.AddTab(new InternetTab, QCoreApplication::translate("ClockSettings", "Internet Time"), QStringLiteral("internet"));
    window.show();
    return app.exec();
}
