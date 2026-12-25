// SPDX-License-Identifier: BSD-2-Clause
//   FileManager [PATH | computer:/ | control:/ | trash:/ | --empty-trash | --search |
//                --paste DIRECTORY | --properties PATH]
#include "FolderTree.h"
#include "MainWindow.h"
#include "PropertiesDialog.h"
#include "SearchWindow.h"
#include "TrashView.h"

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("File Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.FileManager"));
    auto const argument = app.arguments().value(1);
    if (argument == QLatin1String("--empty-trash")) {
        TrashView::Empty(nullptr);
        return 0;
    }
    if (argument.startsWith(QLatin1String("trash:"))) {
        (new MainWindow(TrashPlace))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--open")) {
        Launcher().OpenFile(QFileInfo(app.arguments().value(2)));
        return 0;
    }
    if (argument == QLatin1String("--search")) {
        (new SearchWindow(QDir::homePath()))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--properties")) {
        (new PropertiesDialog(QFileInfo(app.arguments().value(2)), nullptr))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--paste")) {
        // The clipboard only talks to the program with the focus, which a
        // window gets.
        auto* window = new MainWindow(app.arguments().value(2));
        window->PasteOnceActive();
        window->show();
        return app.exec();
    }
    if (argument == ComputerPlace || argument == ControlPlace) {
        (new MainWindow(argument))->show();
        return app.exec();
    }
    auto const path = argument.isEmpty() ? QDir::homePath()
                                         : QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();
    auto* window = new MainWindow(path, argument.isEmpty());
    window->show();
    return app.exec();
}
