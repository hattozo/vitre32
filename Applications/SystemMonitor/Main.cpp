// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorWindow.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("System Monitor"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SystemMonitor"));
    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption const tab({ QStringLiteral("t"), QStringLiteral("open-tab") }, QStringLiteral("Tab: processes, graphs, fs or network"), QStringLiteral("tab"));
    parser.addOption(tab);
    parser.process(app);
    Vitre32::MonitorWindow window;
    window.OpenTab(parser.value(tab));
    window.show();
    return app.exec();
}
