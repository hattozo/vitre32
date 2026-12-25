// SPDX-License-Identifier: BSD-2-Clause
//   Applets keyboard | accessibility | power [schemes | meter] | regional | fonts [FILE] | users | network
#include "Widgets.h"

#include <QApplication>
#include <QUrl>

#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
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
        { "users", "UserAccounts", ShowUsers },
        { "network", "NetworkConnections", ShowNetwork },
        { "fonts", "Fonts", [] { ShowFonts(QUrl::fromUserInput(QCoreApplication::arguments().value(2), QString(), QUrl::AssumeLocalFile).toLocalFile()); } },
    };
    for (auto const& applet : applets) {
        if (name != QLatin1String(applet.argument))
            continue;
        app.setDesktopFileName(QStringLiteral("org.vitre32.") + QLatin1String(applet.id));
        applet.show();
        return app.exec();
    }
    std::cerr << "usage: Applets keyboard | accessibility | power | regional | fonts [FILE] | users | network\n";
    return 2;
}
