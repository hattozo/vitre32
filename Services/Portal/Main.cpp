// SPDX-License-Identifier: BSD-2-Clause
// Portal [--take-over | --release]
//   --take-over  first ends the programs that another desktop left behind
//   --release    only does that, when Vitre32 ends
#include "AppChooser.h"
#include "FileChooser.h"
#include "GlobalShortcuts.h"
#include "Inhibit.h"
#include "ScreenCast.h"

#include <LibVitreCore/Log.h>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QFile>

#include <csignal>
#include <cstring>

// All desktops of a user share one message bus. Whoever came first started
// xdg-desktop-portal, which goes on asking that desktop's programs, and opens
// its windows there. The bus starts it again when someone needs it, then with
// the current environment.
static void EndOtherPortals()
{
    auto const* bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return;
    for (auto const& name : { "org.freedesktop.portal.Desktop", "org.freedesktop.impl.portal.desktop.gtk" }) {
        QDBusReply<uint> const pid = bus->servicePid(QLatin1String(name));
        if (pid.isValid() && pid.value() > 1)
            ::kill(pid_t(pid.value()), SIGTERM);
    }
}

// One that another desktop's file manager left in the background would go on answering
// browsers that want to show a file, before our FolderService. One that somebody started
// is left alone.
static void EndOtherFileManager()
{
    auto const* bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return;
    QDBusReply<uint> const pid = bus->servicePid(QStringLiteral("org.freedesktop.FileManager1"));
    if (!pid.isValid() || pid.value() <= 1)
        return;
    QFile file(QStringLiteral("/proc/%1/cmdline").arg(pid.value()));
    if (file.open(QIODevice::ReadOnly) && file.readAll().split('\0').contains("--daemon"))
        ::kill(pid_t(pid.value()), SIGTERM);
}

int main(int argc, char** argv)
{
    using namespace Vitre;
    if (argc == 2 && std::strcmp(argv[1], "--release") == 0) {
        QCoreApplication const app(argc, argv);
        EndOtherPortals();
        return 0;
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Portal"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Portal"));
    app.setQuitOnLastWindowClosed(false);

    CaptureDisplay display;
    if (!display.IsUsable()) {
        Log(LogLevel::Error, "Portal", "this compositor offers no way to capture the screen");
        return 1;
    }
    ScreenCast screenCast(display);
    // More interfaces of the same object
    new GlobalShortcuts(screenCast);
    new AppChooser(screenCast);
    new FileChooser(screenCast);
    new InhibitPortal(screenCast);
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &screenCast,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties | QDBusConnection::ExportAdaptors)
        || !bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.vitre32"))) {
        Log(LogLevel::Error, "Portal", "cannot offer screen sharing: " + bus.lastError().message().toStdString());
        return 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--take-over") == 0) {
        EndOtherPortals();
        EndOtherFileManager();
    }
    return app.exec();
}
