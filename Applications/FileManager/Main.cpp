// SPDX-License-Identifier: BSD-2-Clause
//   FileManager [PATH | computer:/ | control:/ | trash:/ | --empty-trash | --search [NAME] |
//                --paste DIRECTORY | --transfer copy|move DIRECTORY FILE... | --properties PATH |
//                --select FILE... |
//                --format PATH]
#include "ControlPages.h"
#include "FolderTree.h"
#include "Drives.h"
#include "FileOperation.h"
#include "LibraryPages.h"
#include "MainWindow.h"
#include "PropertiesDialog.h"
#include "SearchWindow.h"
#include "TrashView.h"
#include "VistaBars.h"

#include <LibVitreShell/RootFiles.h>

#include <QApplication>
#include <QDir>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

int main(int argc, char** argv)
{
    using namespace Vitre;
    // A window that acts as root: see RootFiles::OpenWindow(). It looks like the
    // others, but nothing of root's may end up among the user's settings.
    std::unique_ptr<QTemporaryDir> home;
    bool const asRoot = argc == 4 && qstrcmp(argv[1], "--administrator") == 0;
    if (asRoot) {
        home = std::make_unique<QTemporaryDir>(QStringLiteral("/tmp/vitre32-administrator-XXXXXX"));
        auto const settings = QString::fromLocal8Bit(argv[2]);
        if (!home->isValid() || !QDir(home->path()).mkpath(QStringLiteral("Vitre32")))
            return 1;
        QFile::copy(settings, home->filePath(QStringLiteral("Vitre32/Settings.ini")));
        qputenv("XDG_CONFIG_HOME", home->path().toLocal8Bit());
        qputenv("XDG_RUNTIME_DIR", home->path().toLocal8Bit());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
        if (auto const* root = ::getpwuid(::geteuid()); root && root->pw_dir)
            qputenv("HOME", root->pw_dir);
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("File Manager"));
    // Only Explorer has the Control Panel.
    ControlNames() = { &ControlPages::IsElsewhere, &ControlPages::ParentOf, &ControlPages::NameOf, &ControlPages::IconOf, [] {
        QList<ControlPlaces::Category> categories;
        for (auto const& each : ControlPages::Categories())
            categories << ControlPlaces::Category { each.id, each.name, each.icon };
        return categories;
    } };
    app.setDesktopFileName(QStringLiteral("org.vitre32.FileManager"));
    auto const argument = app.arguments().value(1);
    if (asRoot) {
        RootFiles::BecomeWindow();
        // The window that asked for the password is gone, and with it the
        // permission.
        QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
        QObject::connect(&input, &QSocketNotifier::activated, &app, [] {
            char buffer[256];
            if (::read(STDIN_FILENO, buffer, sizeof buffer) <= 0)
                QCoreApplication::exit();
        });
        (new MainWindow(app.arguments().value(3)))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--empty-trash")) {
        TrashView::Empty(nullptr);
        return 0;
    }
    if (argument.startsWith(QLatin1String("trash:"))) {
        (new MainWindow(TrashPlace))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--trash")) {
        // From the start menu: with the same questions as in a window
        MainWindow(QFileInfo(app.arguments().value(2)).path()).Trash(app.arguments().mid(2));
        return 0;
    }
    if (argument == QLatin1String("--open")) {
        Launcher().OpenFile(QFileInfo(app.arguments().value(2)));
        return 0;
    }
    if (argument == QLatin1String("--search")) {
        (new SearchWindow(QDir::homePath(), app.arguments().value(2)))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--search-in")) {
        (new SearchWindow(app.arguments().value(2)))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--explore")) {
        (new MainWindow(app.arguments().value(2), true))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--properties")) {
        auto const file = app.arguments().value(2);
        if (file.startsWith(ControlPlace)) {
            auto const library = Library::FindPage(file.mid(ControlPlace.size()));
            return library ? LibraryProperties(*library, nullptr).exec(), 0 : 1;
        }
        if (!Drives::DeviceOf(file).isEmpty())
            (new DriveProperties(file))->show();
        else
            (new PropertiesDialog(QFileInfo(file), nullptr))->show();
        return app.exec();
    }
    if (argument == QLatin1String("--format")) {
        return Drives::ShowFormat(app.arguments().value(2)) ? app.exec() : 1;
    }
    if (argument == QLatin1String("--folder-options")) {
        ShowFolderOptions(nullptr);
        return app.exec();
    }
    if (argument == QLatin1String("--transfer")) {
        // Asked for by a file dialog, whose program must not wait for it
        auto const files = app.arguments().mid(4);
        if (files.isEmpty())
            return 2;
        FileOperation::Start(app.arguments().value(2) == QLatin1String("move") ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, app.arguments().value(3));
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
    if (argument == QLatin1String("--select")) {
        auto const files = app.arguments().mid(2);
        if (files.isEmpty())
            return 2;
        auto* window = new MainWindow(QFileInfo(files.first()).path());
        window->SelectFiles(files);
        window->show();
        return app.exec();
    }
    if (argument.startsWith(ControlPlace) && MainWindow::IsShown(argument))
        return 0;
    if (argument == ComputerPlace || argument.startsWith(ControlPlace)) {
        (new MainWindow(argument))->show();
        return app.exec();
    }
    auto const path = argument.isEmpty() ? QDir::homePath()
                                         : QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();
    auto* window = new MainWindow(path, argument.isEmpty());
    window->show();
    return app.exec();
}
