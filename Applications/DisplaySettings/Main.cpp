// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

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

    SettingsWindow window(QCoreApplication::translate("DisplaySettings", "Display Properties"));
    auto* background = new BackgroundTab;
    window.AddTab(background, QCoreApplication::translate("DisplaySettings", "Background"), QStringLiteral("background"));
    window.AddTab(new ScreenSaverTab, QCoreApplication::translate("DisplaySettings", "Screen Saver"), QStringLiteral("screensaver"));
    window.AddTab(new AppearanceTab(*background), QCoreApplication::translate("DisplaySettings", "Appearance"), QStringLiteral("appearance"));
    window.AddTab(new EffectsTab, QCoreApplication::translate("DisplaySettings", "Effects"), QStringLiteral("effects"));
    window.AddTab(new MonitorTab, QCoreApplication::translate("DisplaySettings", "Settings"), QStringLiteral("settings"));
    window.OpenTab(parser.value(tab));
    window.show();
    return app.exec();
}
