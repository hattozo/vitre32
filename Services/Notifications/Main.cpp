// SPDX-License-Identifier: BSD-2-Clause
// Shows the notifications of programs, as org.freedesktop.Notifications.
#include "NotificationService.h"

#include <LibVitre32Core/Log.h>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Notifications"));
    app.setQuitOnLastWindowClosed(false);

    NotificationService service;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()
        || !bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &service, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
        Log(LogLevel::Error, "Notifications", "there is no message bus");
        return 1;
    }
    // Another desktop of this user may have it, and then this waits.
    auto const name = QStringLiteral("org.freedesktop.Notifications");
    auto const answer = bus.interface()->registerService(name, QDBusConnectionInterface::ReplaceExistingService, QDBusConnectionInterface::AllowReplacement);
    if (answer.value() != QDBusConnectionInterface::ServiceRegistered) {
        Log(LogLevel::Warning, "Notifications", "another program shows notifications, waiting for it to end");
        bus.interface()->registerService(name, QDBusConnectionInterface::QueueService, QDBusConnectionInterface::AllowReplacement);
    }
    return app.exec();
}
