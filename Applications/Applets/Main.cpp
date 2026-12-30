// SPDX-License-Identifier: BSD-2-Clause
//   Applets keyboard | accessibility | power [schemes | meter] | regional | fonts [FILE] | users | network |
//       mobility | defaults | desktop | performance | cleanup | charmap | notes | sysinfo | controllers |
//       magnifier | printers | recorder | indexing | boot | security | msconfig [general | boot | services | startup | tools]
#include "Widgets.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QUrl>

#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    UseExplorerDialogs();
    auto const name = app.arguments().value(1);
    struct {
        char const* argument;
        char const* id;
        void (*show)();
    } static constexpr applets[] = {
        { "keyboard", "KeyboardSettings", ShowKeyboard },
        { "accessibility", "AccessibilityOptions", ShowAccessibility },
        { "power", "PowerOptions", [] { ShowPower(QCoreApplication::arguments().value(2)); } },
        { "regional", "RegionalOptions", ShowRegional },
        { "defaults", "DefaultPrograms", ShowDefaults },
        { "desktop", "DisplaySettings", ShowDesktopIcons },
        { "users", "UserAccounts", ShowUsers },
        { "network", "NetworkConnections", ShowNetwork },
        { "mobility", "MobilityCenter", ShowMobility },
        { "performance", "PerformanceOptions", ShowPerformance },
        { "cleanup", "DiskCleanup", ShowCleanup },
        { "charmap", "CharacterMap", ShowCharacterMap },
        { "notes", "StickyNotes", ShowStickyNotes },
        { "sysinfo", "SystemInformation", ShowSystemInformation },
        { "msconfig", "SystemConfiguration", ShowSystemConfiguration },
        { "controllers", "GameControllers", ShowGameControllers },
        { "magnifier", "Magnifier", ShowMagnifier },
        { "printers", "Printers", ShowPrinters },
        { "recorder", "SoundRecorder", ShowRecorder },
        { "indexing", "IndexingOptions", ShowIndexing },
        { "boot", "BootScreen", ShowBoot },
        { "security", "SecurityCenter", ShowSecurityCenter },
        { "fonts", "Fonts", [] { ShowFonts(QUrl::fromUserInput(QCoreApplication::arguments().value(2), QString(), QUrl::AssumeLocalFile).toLocalFile()); } },
    };
    for (auto const& applet : applets) {
        if (name != QLatin1String(applet.argument))
            continue;
        app.setDesktopFileName(QStringLiteral("org.vitre32.") + QLatin1String(applet.id));
        // Several fonts can be looked at beside each other.
        auto const more = app.arguments().value(2);
        bool const isFile = name == QLatin1String("fonts") && !more.isEmpty();
        OnlyOne onlyOne(name + (name == QLatin1String("power") && more == QLatin1String("meter") ? QStringLiteral("-meter") : name == QLatin1String("users") && more == QLatin1String("list") ? QStringLiteral("-list") : QString()));
        if (!isFile && !onlyOne.Start())
            return 0;
        applet.show();
        return app.exec();
    }
    std::cerr << "usage: Applets keyboard | accessibility | power | regional | fonts [FILE] | users | network | mobility | defaults | desktop | performance | cleanup | charmap | notes | sysinfo | controllers | magnifier | printers | recorder | indexing | boot | security | msconfig\n";
    return 2;
}
