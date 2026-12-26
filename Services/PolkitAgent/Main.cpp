// SPDX-License-Identifier: BSD-2-Clause
// Asks for the password when a program needs the rights of an administrator from
// polkit, as User Account Control does.
#include "Agent.h"
#include "Helper.h"

#include <LibVitreCore/Log.h>

#include <QApplication>
#include <QDBusConnection>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PolkitAgent"));
    app.setQuitOnLastWindowClosed(false);
    if (!Helper::IsInstalled() || !QDBusConnection::systemBus().isConnected()) {
        Log(LogLevel::Info, "PolkitAgent", "there is no polkit on this computer");
        return 1;
    }
    Agent agent;
    agent.Register();
    return app.exec();
}
