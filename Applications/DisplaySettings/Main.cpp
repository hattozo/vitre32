// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Display Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.DisplaySettings"));
    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption const tab({ QStringLiteral("t"), QStringLiteral("open-tab") },
        QStringLiteral("Tab: background, themes, fonts, monitor, workspaces or effects"), QStringLiteral("tab"));
    parser.addOption(tab);
    parser.process(app);

    SettingsWindow window(QStringLiteral("Display Settings"));
    auto* background = new BackgroundTab;
    window.AddTab(background, QCoreApplication::translate("DisplaySettings", "Background"), QStringLiteral("background"));
    window.AddTab(new ThemesTab(*background), QCoreApplication::translate("DisplaySettings", "Themes"), QStringLiteral("themes"));
    window.AddTab(new FontsTab, QCoreApplication::translate("DisplaySettings", "Fonts"), QStringLiteral("fonts"));
    window.AddTab(new MonitorTab, QCoreApplication::translate("DisplaySettings", "Monitor"), QStringLiteral("monitor"));
    window.AddTab(new WorkspacesTab, QCoreApplication::translate("DisplaySettings", "Workspaces"), QStringLiteral("workspaces"));
    window.AddTab(new EffectsTab, QCoreApplication::translate("DisplaySettings", "Effects"), QStringLiteral("effects"));
    window.OpenTab(parser.value(tab));
    window.show();
    return app.exec();
}
