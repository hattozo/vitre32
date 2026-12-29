// SPDX-License-Identifier: BSD-2-Clause
// Backup and Restore:
//   Backup               the page of the Control Panel, or the window of 2000 and XP
//   Backup setup|now|details|restore|restore-from|image|space|repair-disc|turn-on|turn-off
//   Backup --run         by the timer, without a window
#include "Runner.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/VistaBars.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QIcon>

#include <cstring>

int main(int argc, char** argv)
{
    using namespace Vitre;
    if (argc == 2 && std::strcmp(argv[1], "--run") == 0)
        return RunBySchedule(argc, argv);
    QApplication app(argc, argv);
    app.setApplicationName(BackupText("Backup"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Backup"));
    auto const what = app.arguments().value(1);
    if (what == QLatin1String("now")) {
        app.setQuitOnLastWindowClosed(false); // it has none but for the password
        BackUpNow();
        return 0;
    }
    if (what.isEmpty() && HasVistaExplorer() && XdgPaths::IsSince("Vista"))
        return Launcher::Run({ app.applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/BackupAndRestore") }) ? 0 : 1;
    OnlyOne onlyOne(QStringLiteral("Backup-") + what);
    if (!onlyOne.Start())
        return 0;
    if (what == QLatin1String("setup"))
        SetUpBackup();
    else if (what == QLatin1String("turn-on") || what == QLatin1String("turn-off"))
        PauseSchedule(what == QLatin1String("turn-off"));
    else if (what == QLatin1String("details"))
        ShowBackupDetails();
    else if (what == QLatin1String("restore") || what == QLatin1String("restore-from"))
        RestoreFiles(what != QLatin1String("restore"));
    else if (what == QLatin1String("image"))
        MakeSystemImage();
    else if (what == QLatin1String("space"))
        ManageSpace();
    else if (what == QLatin1String("repair-disc"))
        MakeRepairDisc();
    else
        ShowOldBackup();
    return 0;
}
