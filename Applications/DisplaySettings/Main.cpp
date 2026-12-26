// SPDX-License-Identifier: BSD-2-Clause
#include "StyleTab.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Display Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.DisplaySettings"));
    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption const tab({ QStringLiteral("t"), QStringLiteral("open-tab") },
        QStringLiteral("Tab: background, screensaver, appearance, effects or settings"), QStringLiteral("tab"));
    parser.addOption(tab);
    parser.process(app);
    OnlyOne onlyOne(QStringLiteral("DisplaySettings"));
    if (!onlyOne.Start(parser.value(tab)))
        return 0;

    SettingsWindow window(XdgPaths::IsSince("Vista") ? QCoreApplication::translate("DisplaySettings", "Display Settings") : QCoreApplication::translate("DisplaySettings", "Display Properties"));
    window.SetSize(398, 422);
    auto* background = new BackgroundTab;
    if (XdgPaths::Edition() == "XP") {
        auto* style = new StyleTab(*background);
        window.AddTab(new ThemesTab(*background, *style), QCoreApplication::translate("DisplaySettings", "Themes"), QStringLiteral("themes"));
        window.AddTab(background, QCoreApplication::translate("DisplaySettings", "Desktop"), QStringLiteral("background"));
        window.AddTab(new ScreenSaverTab, QCoreApplication::translate("DisplaySettings", "Screen Saver"), QStringLiteral("screensaver"));
        window.AddTab(style, QCoreApplication::translate("DisplaySettings", "Appearance"), QStringLiteral("appearance"));
        window.AddTab(new MonitorTab, QCoreApplication::translate("DisplaySettings", "Settings"), QStringLiteral("settings"));
        auto const open = [&window](QString const& tab) { window.OpenTab(tab == QLatin1String("effects") ? QStringLiteral("appearance") : tab); };
        open(parser.value(tab));
        QObject::connect(&onlyOne, &OnlyOne::Wanted, &window, open);
        window.show();
        return app.exec();
    }
    window.AddTab(background, QCoreApplication::translate("DisplaySettings", "Background"), QStringLiteral("background"));
    window.AddTab(new ScreenSaverTab, QCoreApplication::translate("DisplaySettings", "Screen Saver"), QStringLiteral("screensaver"));
    window.AddTab(new AppearanceTab(*background), QCoreApplication::translate("DisplaySettings", "Appearance"), QStringLiteral("appearance"));
    window.AddTab(new EffectsTab, QCoreApplication::translate("DisplaySettings", "Effects"), QStringLiteral("effects"));
    window.AddTab(new MonitorTab, QCoreApplication::translate("DisplaySettings", "Settings"), QStringLiteral("settings"));
    window.OpenTab(parser.value(tab));
    QObject::connect(&onlyOne, &OnlyOne::Wanted, &window, &SettingsWindow::OpenTab);
    window.show();
    return app.exec();
}
