// SPDX-License-Identifier: BSD-2-Clause
//   FileManager [PATH | trash:/ | --empty-trash]
#include "MainWindow.h"
#include "TrashWindow.h"

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("File Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.FileManager"));
    auto const argument = app.arguments().value(1);
    if (argument == QLatin1String("--empty-trash")) {
        TrashWindow::Empty(nullptr);
        return 0;
    }
    if (argument.startsWith(QLatin1String("trash:"))) {
        (new TrashWindow)->show();
        return app.exec();
    }
    auto const path = argument.isEmpty() ? QDir::homePath()
                                         : QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();
    auto* window = new MainWindow(path);
    window->show();
    return app.exec();
}
