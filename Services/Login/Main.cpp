// SPDX-License-Identifier: BSD-2-Clause
// The login screen, which runs as the session of a WindowServer. greetd tells
// it in $GREETD_SOCK where to find it.
#include "LoginWindow.h"

#include <QApplication>
#include <QDir>
#include <QStandardPaths>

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
    LoginWindow window(client, LoadSessions(), UserNames(), directory + QStringLiteral("/Login.ini"), import);
    QObject::connect(&window, &QDialog::accepted, &app, &QApplication::quit, Qt::QueuedConnection);
    window.show();
    return app.exec();
}
