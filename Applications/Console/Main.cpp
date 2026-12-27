// SPDX-License-Identifier: BSD-2-Clause
//   Console policy | services | events | tasks | users | disks | performance | computer
// The administrative tools, each of them a file for the same program in Windows (.msc).
#include "Console.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

#include <iostream>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Console", text); }
static QIcon Icon(char const* name, char const* fallback) { return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback))); }

static ConsoleNode Services() { return { QStringLiteral("services"), Tr("Services"), Icon("services-manager", "preferences-system"), MakeServicesPage, {}, false, Tr("Starts, stops, and configures what runs in the background.") }; }

static ConsoleNode Events()
{
    auto const icon = Icon("event-viewer", "text-x-generic");
    auto const folder = QIcon::fromTheme(QStringLiteral("folder"));
    auto const log = [&](char const* id, QString const& name) { return ConsoleNode { QStringLiteral("events:") + QLatin1String(id), name, icon, [id] { return MakeEventsPage(QLatin1String(id)); } }; };
    ConsoleNode const logs { QStringLiteral("events:logs"), XdgPaths::IsSince("Vista") ? Tr("Windows Logs") : Tr("Logs"), folder, {}, { log("Application", Tr("Application")), log("Security", Tr("Security")), log("System", Tr("System")) }, true, Tr("What programs, the system and its services have reported.") };
    ConsoleNode const views { QStringLiteral("events:views"), Tr("Custom Views"), folder, {}, { log("Errors and warnings", Tr("Administrative Events")) }, true, Tr("The errors and warnings of all logs.") };
    if (!XdgPaths::IsSince("Vista"))
        return { QStringLiteral("events"), Tr("Event Viewer (Local)"), icon, {}, { logs.children[0], logs.children[1], logs.children[2], views.children[0] }, true, Tr("Displays messages of programs and of the system.") };
    return { QStringLiteral("events"), Tr("Event Viewer (Local)"), icon, {}, { views, logs }, true, Tr("Displays messages of programs and of the system.") };
}

static ConsoleNode TaskScheduler()
{
    auto const icon = Icon("task-scheduler", "appointment-new");
    return { QStringLiteral("tasks"), Tr("Task Scheduler (Local)"), icon, [] { return MakeTasksPage(false); }, { { QStringLiteral("tasks:library"), Tr("Task Scheduler Library"), QIcon::fromTheme(QStringLiteral("folder")), [] { return MakeTasksPage(true); } } }, true, Tr("Starts programs at the times that you choose.") };
}

static ConsoleNode UsersAndGroups()
{
    auto const folder = QIcon::fromTheme(QStringLiteral("folder"));
    return { QStringLiteral("users"), Tr("Local Users and Groups (Local)"), Icon("local-users", "system-users"), {}, { { QStringLiteral("users:users"), Tr("Users"), folder, [] { return MakeUsersPage(false); } }, { QStringLiteral("users:groups"), Tr("Groups"), folder, [] { return MakeUsersPage(true); } } }, true, Tr("Manages who may use this computer.") };
}

static ConsoleNode Disks() { return { QStringLiteral("disks"), Tr("Disk Management"), Icon("disk-management", "drive-harddisk"), MakeDisksPage, {}, false, Tr("Shows the disks of this computer and what is on them.") }; }
static ConsoleNode Performance() { return { QStringLiteral("performance"), Tr("Performance Monitor"), Icon("performance-monitor", "utilities-system-monitor"), MakePerformancePage, {}, false, Tr("Shows how busy the processor, the memory, the disks and the network are.") }; }

static ConsoleNode Computer()
{
    auto const icon = Icon("computer-management", "computer");
    ConsoleNode const devices { QStringLiteral("devices"), Tr("Device Manager"), Icon("device-manager", "computer"), [] { return MakeLinkPage(Tr("Device Manager shows the devices of this computer in a window of its own."), Tr("Open Device Manager"), { QStringLiteral("DeviceManager") }); }, {}, false, Tr("Lists the devices of this computer.") };
    return { QStringLiteral("computer"), Tr("Computer Management (Local)"), icon, {},
        { { QStringLiteral("computer:system"), Tr("System Tools"), Icon("management-tools", "applications-system"), {}, { TaskScheduler(), Events(), UsersAndGroups(), Performance(), devices }, true },
            { QStringLiteral("computer:storage"), Tr("Storage"), Icon("management-storage", "drive-harddisk"), {}, { Disks() }, true },
            { QStringLiteral("computer:services"), Tr("Services and Applications"), Icon("management-services", "applications-system"), {}, { Services() }, true } },
        true };
}

}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    UseExplorerDialogs();
    auto const name = app.arguments().value(1);
    struct {
        char const* argument;
        char const* id;
        QString title;
        ConsoleNode (*root)();
        bool hasActions; // as the original has it at first
    } const consoles[] = {
        { "policy", "GroupPolicy", XdgPaths::IsSince("Vista") ? Tr("Local Group Policy Editor") : Tr("Group Policy"), PolicyNode, false },
        { "services", "Services", Tr("Services"), [] {
             auto node = Services();
             node.name = Tr("Services (Local)");
             return node;
         },
            false },
        { "events", "EventViewer", Tr("Event Viewer"), Events, true },
        { "tasks", "TaskScheduler", XdgPaths::IsSince("Vista") ? Tr("Task Scheduler") : Tr("Scheduled Tasks"), TaskScheduler, true },
        { "users", "LocalUsers", Tr("Local Users and Groups"), UsersAndGroups, true },
        { "disks", "DiskManagement", Tr("Disk Management"), Disks, false },
        { "performance", "PerformanceMonitor", Tr("Performance Monitor"), Performance, false },
        { "computer", "ComputerManagement", Tr("Computer Management"), Computer, true },
    };
    for (auto const& console : consoles) {
        if (name != QLatin1String(console.argument))
            continue;
        app.setDesktopFileName(QStringLiteral("org.vitre32.") + QLatin1String(console.id));
        OnlyOne onlyOne(QStringLiteral("Console-") + name);
        if (!onlyOne.Start())
            return 0;
        auto const root = console.root();
        auto* window = new ConsoleWindow(console.title, root.icon, root, console.hasActions);
        if (name == QLatin1String("events"))
            window->Show(QStringLiteral("events:System"));
        window->show();
        return app.exec();
    }
    std::cerr << "usage: Console policy | services | events | tasks | users | disks | performance | computer\n";
    return 2;
}
