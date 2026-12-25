// SPDX-License-Identifier: BSD-2-Clause
// The login screen, which runs as the session of a WindowServer. greetd tells
// it in $GREETD_SOCK where to find it.
#include "LoginWindow.h"
#include "WelcomeWindow.h"

#include <LibVitreShell/Welcome.h>

#include <QApplication>
#include <QDir>
#include <QStandardPaths>

#include <functional>
#include <memory>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Login"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Login"));
    app.setQuitOnLastWindowClosed(false);

    GreetdClient client(qEnvironmentVariable("GREETD_SOCK"));
    auto const directory = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/Vitre32");
    QDir().mkpath(directory);
    QStringList import;
    if (auto const program = qEnvironmentVariable("VITRE_LOGIN"); !program.isEmpty())
        import = { program, QStringLiteral("--import") };
    auto const state = directory + QStringLiteral("/Login.ini");
    auto const sessions = LoadSessions();
    auto const users = UserNames();
    // Only one of them exists at a time, as both listen to greetd.
    std::unique_ptr<QWidget> window;
    std::function<void(bool)> open = [&](bool welcome) {
        window.reset();
        if (welcome) {
            auto* screen = new WelcomeWindow(client, sessions, users, state);
            window.reset(screen);
            QObject::connect(screen, &WelcomeWindow::LoggedOn, &app, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection); // quit() would ask the window, which refuses
            QObject::connect(screen, &WelcomeWindow::ClassicWanted, &app, [&open] { open(false); }, Qt::QueuedConnection);
            screen->showFullScreen();
            return;
        }
        auto* dialog = new LoginWindow(client, sessions, users, state, import);
        window.reset(dialog);
        if (Welcome::IsAvailable() && !users.isEmpty())
            dialog->OfferWelcome();
        QObject::connect(dialog, &LoginWindow::WelcomeWanted, &app, [&open] { open(true); }, Qt::QueuedConnection);
        QObject::connect(dialog, &QDialog::accepted, &app, &QApplication::quit, Qt::QueuedConnection);
        dialog->show();
    };
    open(Welcome::IsWanted() && !users.isEmpty());
    return app.exec();
}
